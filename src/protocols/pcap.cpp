#include "frame.h"
#include <QFile>
#include <QtEndian>
#include <stdexcept>

namespace protocol
{
    namespace
    {
        void require(bool ok)
        {
            if (!ok)
                throw std::runtime_error("PCAP ungültig, abgeschnitten oder ungeeigneter Linktyp");
        }

        std::optional<Frame> radiotap(QByteArrayView record, Metadata rx)
        {
            require(record.size() >= 8 && !record[0]);
            int size = qFromLittleEndian<quint16>(record.data() + 2);
            require(size >= 8 && size <= record.size());
            auto mask = qFromLittleEndian<quint32>(record.data() + 4);
            int i = 8;
            while (record[i - 1] & 0x80)
            {
                i += 4;
                require(i <= size);
            }
            Trailer trailer = Trailer::Auto;
            bool bad = false;
            // The presence bitmap fixes the layout of the first six fields.
            constexpr int widths[] = {8, 1, 1, 4, 2, 1}, alignment[] = {8, 1, 1, 2, 2, 1};
            for (int bit = 0; bit < 6; bit++)
            {
                if (!(mask & (1u << bit)))
                    continue;
                i = (i + alignment[bit] - 1) & -alignment[bit];
                require(i + widths[bit] <= size);
                if (bit == 1)
                {
                    trailer = (record[i] & 16) ? Trailer::Present : Trailer::Absent;
                    bad = record[i] & 64;
                }
                else if (bit == 2 && !(record[i] & 0x80))
                    rx.mbps = quint8(record[i]) * .5;
                else if (bit == 3)
                {
                    int mhz = qFromLittleEndian<quint16>(record.data() + i);
                    if (mhz >= 2412 && mhz <= 2472 && (mhz - 2407) % 5 == 0)
                        rx.channel = (mhz - 2407) / 5;
                    else if (mhz == 2484)
                        rx.channel = 14;
                    else if (mhz >= 5000 && mhz < 5950)
                        rx.channel = (mhz - 5000) / 5;
                }
                else if (bit == 5)
                {
                    rx.level = qint8(record[i]);
                    rx.dbm = true;
                }
                i += widths[bit];
            }
            return parse(record.sliced(size), rx, trailer, bad);
        }
    } // namespace

    Frames readPcap(const QString& path)
    {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly))
            throw std::runtime_error(f.errorString().toStdString());
        if (f.size() > 64 * 1024 * 1024)
            throw std::runtime_error("Maximal 64 MiB pro PCAP");
        auto header = f.read(24);
        require(header.size() == 24);
        auto magic = qFromLittleEndian<quint32>(header.data());
        bool big = magic == 0xd4c3b2a1 || magic == 0x4d3cb2a1;
        auto word = [&](const char* p)
        {
            return big ? qFromBigEndian<quint32>(p) : qFromLittleEndian<quint32>(p);
        };
        magic = word(header.data());
        require(magic == 0xa1b2c3d4 || magic == 0xa1b23c4d);
        double scale = magic == 0xa1b23c4d ? 1e9 : 1e6;
        auto network = word(header.data() + 20);
        int link = network & 65535;
        require(link == 105 || link == 127);
        Trailer trailer = Trailer::Auto;
        if (network & (1u << 26))
        {
            require((network >> 28) == 0 || (network >> 28) == 2);
            trailer = (network >> 28) ? Trailer::Present : Trailer::Absent;
        }
        Frames frames;
        while (!f.atEnd())
        {
            auto record = f.read(16);
            require(record.size() == 16);
            auto n = word(record.data() + 8);
            require(n <= 65536 && n <= word(record.data() + 12) && word(record.data() + 4) < scale);
            auto bytes = f.read(n);
            require(bytes.size() == n);
            if (n != word(record.data() + 12))
                continue;
            Metadata rx{word(record.data()) + word(record.data() + 4) / scale};
            auto frame = link == 127 ? radiotap(bytes, rx) : parse(bytes, rx, trailer);
            if (frame)
                frames.push_back(std::move(*frame));
            if (frames.size() > 4096)
                throw std::runtime_error("Maximal 4096 passende Frames pro PCAP");
        }
        return frames;
    }
} // namespace protocol
