#include "dsss.h"
#include <algorithm>
#include <QtEndian>

namespace protocol
{
    quint16 plcpCrc(QByteArrayView bytes)
    {
        quint16 crc = 0xffff;
        for (quint8 b : bytes)
        {
            crc ^= b;
            for (int i = 0; i < 8; i++)
                crc = quint16((crc >> 1) ^ ((crc & 1) ? 0x8408 : 0));
        }
        return quint16(~crc);
    }

    namespace
    {
        constexpr int symbol = 22;

        IQ despread(const IQ* p)
        {
            static constexpr int barker[] = {1, -1, 1, 1, -1, 1, 1, 1, -1, -1, -1};
            IQ sum{};
            for (int i = 0; i < 11; i++)
                sum += (p[2 * i] + p[2 * i + 1]) * float(barker[i]);
            return sum;
        }

        // Six probe symbols per search window. Normalize by input power so the
        // detector does not depend on the receiver gain.
        int timing(const IQ* p)
        {
            float best = .35f;
            int offset = -1;
            for (int k = 0; k < symbol; k++)
            {
                float peak = 0, power = 0;
                for (int i = 0; i < 6; i++)
                {
                    auto* in = p + k + symbol * 5 * i;
                    peak += std::norm(despread(in));
                    for (int j = 0; j < symbol; j++)
                        power += std::norm(in[j]);
                }
                float score = peak / (power * symbol + 1e-16f);
                if (score > best)
                {
                    best = score;
                    offset = k;
                }
            }
            return offset;
        }

        struct Demod
        {
            IQ prev;
            unsigned history = 0;
            IQ diff{};

            int bit(const IQ* p)
            {
                IQ cur = despread(p);
                diff = cur * std::conj(prev);
                prev = cur;
                unsigned raw = diff.real() < 0;
                int plain = (raw ^ (history >> 3) ^ (history >> 6)) & 1;
                history = (history << 1) | raw;
                return plain;
            }
        };

        // Returns consumed samples, zero for an incomplete packet and -1 for no lock.
        int candidate(std::span<const IQ> iq, double start, int channel, Block& result)
        {
            Demod demod{despread(iq.data())};
            quint32 sync = 0;
            int pos = symbol;
            for (; pos <= 160 * symbol; pos += symbol)
            {
                sync = (sync >> 1) | (quint32(demod.bit(iq.data() + pos)) << 31);
                // Long sync ends in scrambled ones. SFD and header go LSB first.
                if (sync == 0xf3a0ffffu)
                    break;
            }
            if (pos > 160 * symbol)
                return -1;
            int preamble = pos - 143 * symbol;
            pos += symbol;
            char header[6] = {};
            for (int k = 0; k < 48; k++, pos += symbol)
                header[k / 8] |= char(demod.bit(iq.data() + pos) << (k % 8));
            int bits = qFromLittleEndian<quint16>(header + 2);
            if (header[0] != 10 || (header[1] & 8) || bits % 8 || bits < 28 * 8 || bits > 2346 * 8 ||
                plcpCrc({header, 4}) != qFromLittleEndian<quint16>(header + 4))
                return -1;
            // Allow a shorter capture when the receiver's sample clock is slower.
            if (pos + bits * symbol - bits / 32 > iq.size())
                return 0;
            QByteArray bytes(bits / 8, 0);
            float power = 0;
            std::vector<IQ> points;
            for (int k = 0; k < bits; k++, pos += symbol)
            {
                if (k % 32 == 0 && pos + 8 * symbol + 1 <= iq.size())
                {
                    // Track sampling-clock drift on long frames. Hysteresis avoids
                    // switching between adjacent taps on noisy symbol boundaries.
                    auto score = [&](int tap)
                    {
                        float energy = 0;
                        for (int j = 0; j < 8; j++)
                            energy += std::norm(despread(iq.data() + pos + tap + j * symbol));
                        return energy;
                    };
                    float early = score(-1), late = score(1);
                    if (std::max(early, late) > 1.2f * score(0))
                        pos += early > late ? -1 : 1;
                }
                if (pos + symbol > iq.size())
                    return 0;
                bytes[k / 8] |= char(demod.bit(iq.data() + pos) << (k % 8));
                if (k < 256)
                    points.push_back(demod.diff);
                for (int j = 0; j < symbol; j++)
                    power += std::norm(iq[pos + j]);
            }
            result.headers++;
            Metadata rx{start + preamble / 22e6, channel, 1, 10 * std::log10(std::max(power / (bits * symbol), 1e-16f))};
            if (auto frame = parse(bytes, rx))
            {
                result.frames.push_back(std::move(*frame));
                result.constellation = std::move(points);
            }
            return pos;
        }
    } // namespace

    Block Dsss::feed(std::span<const IQ> iq, double start, int channel)
    {
        Block result;
        start -= buffer.size() / rate();
        buffer.insert(buffer.end(), iq.begin(), iq.end());
        size_t i = 0;
        while (buffer.size() - i >= 210 * symbol)
        {
            int phase = timing(buffer.data() + i);
            if (phase >= 0)
            {
                auto offset = i + phase;
                int n = candidate(std::span(buffer).subspan(offset), start + offset / rate(), channel, result);
                if (n == 0)
                    break;
                if (n > 0)
                {
                    i = offset + n;
                    continue;
                }
            }
            i += 32 * symbol;
        }
        buffer.erase(buffer.begin(), buffer.begin() + i);
        return result;
    }
} // namespace protocol
