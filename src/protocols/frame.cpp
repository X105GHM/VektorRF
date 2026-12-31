#include "frame.h"
#include <QtEndian>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonDocument>
#include <QSaveFile>
#include <QRegularExpression>
#include <openssl/evp.h>
#include <memory>
#include <stdexcept>

namespace protocol
{
    quint32 crc32(QByteArrayView bytes)
    {
        quint32 crc = ~0u;
        for (quint8 b : bytes)
        {
            crc ^= b;
            for (int i = 0; i < 8; i++)
                crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0);
        }
        return ~crc;
    }

    bool Frame::matches(const QString& filter, const QString& mac) const
    {
        return (filter.isEmpty() || filter == kind) &&
               (source.contains(mac, Qt::CaseInsensitive) || destination.contains(mac, Qt::CaseInsensitive));
    }

    namespace
    {
        bool espNow(QByteArrayView b, Frame& frame)
        {
            constexpr auto oui = "\x18\xfe\x34";
            if (b.size() < 39 || quint8(b[24]) != 127 || b.sliced(25, 3) != oui || b.sliced(16, 6) != "\xff\xff\xff\xff\xff\xff")
                return false;
            int version = 0, count = 0;
            for (int i = 32; i < b.size();)
            {
                if (b.size() - i < 7 || quint8(b[i]) != 221 || b.sliced(i + 2, 3) != oui || b[i + 5] != 4)
                    return false;
                int n = quint8(b[i + 1]), control = quint8(b[i + 6]);
                if (n < 5 || i + 2 + n > b.size() || ++count > 6)
                    return false;
                if (count == 1)
                    version = control & 15;
                if ((version != 1 && version != 2) || (control & 15) != version)
                    return false;
                frame.payload.append(b.data() + i + 7, n - 5);
                i += 2 + n;
                if ((i < b.size()) != (version == 2 && (control & 16)) || frame.payload.size() > 1470)
                    return false;
            }
            frame.kind = "ESP-NOW";
            frame.info = QString("v%1 · %2 Byte").arg(version).arg(frame.payload.size());
            return true;
        }

        bool beacon(QByteArrayView b, Frame& frame)
        {
            if (b.size() < 36)
                return false;
            QString ssid = "(verborgen)";
            QStringList rates;
            for (int i = 36; i < b.size();)
            {
                if (i + 2 > b.size())
                    return false;
                int tag = quint8(b[i]), n = quint8(b[i + 1]);
                i += 2;
                if (i + n > b.size())
                    return false;
                if (tag == 0 && n)
                {
                    if (n > 32)
                        return false;
                    ssid = QString::fromUtf8(b.data() + i, n);
                    for (auto& ch : ssid)
                        if (!ch.isPrint())
                            ch = '?';
                }
                if (tag == 3 && n == 1 && !frame.rx.channel)
                    frame.rx.channel = quint8(b[i]);
                if (tag == 1 || tag == 50)
                    for (int k = 0; k < n && rates.size() < 16; k++)
                        rates << QString::number((b[i + k] & 127) * .5);
                i += n;
            }
            frame.kind = "Beacon";
            frame.info = ssid;
            if (!rates.empty())
                frame.info += " · " + rates.join("/") + " Mbit/s";
            return true;
        }
    } // namespace

    std::optional<Frame> parse(QByteArrayView bytes, Metadata rx, Trailer trailer, bool bad)
    {
        if (bytes.size() < 24 || bytes.size() > 4096 || (bytes[1] & 3))
            return {};
        int type = quint8(bytes[0]);
        if (type != 0x80 && type != 0xd0)
            return {};
        auto mac = [&](int i)
        {
            return QString::fromLatin1(bytes.sliced(i, 6).toByteArray().toHex(':')).toUpper();
        };
        Frame frame;
        frame.rx = rx;
        frame.source = mac(10);
        frame.destination = mac(4);
        frame.sequence = qFromLittleEndian<quint16>(bytes.data() + 22) >> 4;
        frame.bytes = int(bytes.size());
        if (trailer != Trailer::Absent)
        {
            if (bytes.size() < 28)
                return {};
            auto body = bytes.first(bytes.size() - 4);
            if (crc32(body) == qFromLittleEndian<quint32>(bytes.data() + body.size()))
            {
                frame.fcs = Fcs::Good;
                bytes = body;
            }
            else if (trailer == Trailer::Present)
                bad = true;
        }
        if (bad)
        {
            frame.fcs = Fcs::Bad;
            frame.kind = type == 0x80 ? "Beacon" : "Action";
            return frame;
        }
        if (bytes[1] & 0x40)
        {
            frame.kind = "Geschützt";
            if (type == 0xd0 && bytes.size() >= 55 && !(bytes[1] & 0x84) && !(bytes[22] & 15) && !(bytes[4] & 1) && !(bytes[10] & 1) &&
                bytes[26] == 0 && (bytes[27] & 63) == 32 && bytes.sliced(16, 6) == "\xff\xff\xff\xff\xff\xff")
                frame.protectedAction = bytes.toByteArray();
            return frame;
        }
        if ((bytes[1] & 0x84) || (bytes[22] & 15))
            return {};
        if (!(type == 0x80 ? beacon(bytes, frame) : espNow(bytes, frame)))
            return {};
        return frame;
    }

    PeerKey::~PeerKey()
    {
        clear();
    }

    void PeerKey::clear()
    {
        OPENSSL_cleanse(key.data(), key.size());
        address.clear();
    }

    bool PeerKey::configure(QString peer, QByteArrayView hex)
    {
        static const QRegularExpression mac("^[0-9A-F]{2}(:[0-9A-F]{2}){5}$");
        peer = peer.trimmed().toUpper();
        if (!mac.match(peer).hasMatch() || hex.size() != 32)
            return false;
        for (char c : hex)
            if (!(c >= '0' && c <= '9') && !(c >= 'A' && c <= 'F') && !(c >= 'a' && c <= 'f'))
                return false;
        auto bytes = QByteArray::fromHex(QByteArray::fromRawData(hex.data(), hex.size()));
        std::copy(bytes.begin(), bytes.end(), key.begin());
        OPENSSL_cleanse(bytes.data(), size_t(bytes.size()));
        address = peer;
        return true;
    }

    void PeerKey::apply(Frame& frame) const
    {
        const auto& raw = frame.protectedAction;
        if (raw.size() < 55 || raw.size() > 4096 || frame.fcs == Fcs::Bad)
            return;
        frame.kind = "Geschützt";
        frame.info.clear();
        frame.payload.clear();
        if (address.isEmpty() || (frame.source != address && frame.destination != address))
            return;
        // CCMP-128 management frame, three addresses, no QoS or HT Control.
        // Nonce = management flag, transmitter address and the 48-bit packet number.
        auto b = reinterpret_cast<const unsigned char*>(raw.constData());
        unsigned char nonce[13] = {0x10};
        std::copy_n(b + 10, 6, nonce + 1);
        for (int i = 0; i < 6; i++)
            nonce[7 + i] = b[24 + (i < 4 ? 7 - i : 5 - i)];
        unsigned char aad[22] = {b[0], static_cast<unsigned char>(b[1] & 0xc7)};
        std::copy_n(b + 4, 18, aad + 2);
        aad[20] = b[22] & 15;
        unsigned char tag[8];
        int length = int(raw.size()) - 40;
        std::copy_n(b + 32 + length, 8, tag);
        std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)> ctx(EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);
        auto c = ctx.get();
        int n = 0;
        QByteArray plain = raw.left(24);
        plain.resize(24 + length);
        auto out = reinterpret_cast<unsigned char*>(plain.data() + 24);
        if (!c || EVP_DecryptInit_ex(c, EVP_aes_128_ccm(), nullptr, nullptr, nullptr) != 1 ||
            EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_CCM_SET_IVLEN, sizeof nonce, nullptr) != 1 ||
            EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_CCM_SET_TAG, sizeof tag, tag) != 1 ||
            EVP_DecryptInit_ex(c, nullptr, nullptr, key.data(), nonce) != 1 || EVP_DecryptUpdate(c, nullptr, &n, nullptr, length) != 1 ||
            EVP_DecryptUpdate(c, nullptr, &n, aad, sizeof aad) != 1 || EVP_DecryptUpdate(c, out, &n, b + 32, length) != 1 || n != length)
        {
            frame.info = "CCMP nicht bestätigt";
            return;
        }
        if (espNow(plain, frame))
            frame.info += " · CCMP geprüft";
        else
            frame.payload.clear();
        OPENSSL_cleanse(out, length);
    }

    void saveFrames(const QString& path, const Frames& frames, const QString& origin, bool json)
    {
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly))
            throw std::runtime_error(file.errorString().toStdString());
        QByteArray csv = "origin,time_s,channel,type,source,destination,seq,bytes,mbps,level,unit,fcs,payload_hex\n";
        QJsonArray rows;
        for (auto& f : frames)
        {
            QString unit = f.rx.dbm ? "dBm" : "dBFS";
            QString status = f.fcs == Fcs::Good ? "ok" : f.fcs == Fcs::Bad ? "bad" : "unknown";
            QString hex = f.protectedAction.isEmpty() ? QString::fromLatin1(f.payload.toHex()) : QString{};
            if (json)
            {
                rows.append(QJsonObject{{"origin", origin}, {"time_s", f.rx.seconds}, {"channel", f.rx.channel}, {"type", f.kind},
                    {"source", f.source}, {"destination", f.destination}, {"seq", f.sequence}, {"bytes", f.bytes}, {"mbps", f.rx.mbps},
                    {"level", f.rx.level}, {"unit", unit}, {"fcs", status}, {"info", f.info}, {"payload_hex", hex}});
            }
            else
            {
                QStringList row{origin, QString::number(f.rx.seconds, 'f', 9), QString::number(f.rx.channel), f.kind, f.source,
                    f.destination, QString::number(f.sequence), QString::number(f.bytes), QString::number(f.rx.mbps),
                    std::isfinite(f.rx.level) ? QString::number(f.rx.level) : "", unit, status, hex};
                csv += row.join(',').toUtf8() + '\n';
            }
        }
        auto data = json ? QJsonDocument(rows).toJson() : csv;
        if (file.write(data) != data.size() || !file.commit())
            throw std::runtime_error(file.errorString().toStdString());
    }
} // namespace protocol
