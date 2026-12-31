#include "spectrum_packet.h"
#include <algorithm>
#include <cmath>
#include <bit>
#include <cstring>
#include <stdexcept>

namespace vrf
{
    namespace
    {
        uint32_t readWord(const uint8_t* d)
        {
            return d[0] | (uint32_t(d[1]) << 8) | (uint32_t(d[2]) << 16) | (uint32_t(d[3]) << 24);
        }
    } // namespace

    Trace Spectrum::decibels() const
    {
        Trace db(bins);
        for (size_t i = 0; i < bins; ++i)
            db[i] = 10.f * std::log10(std::max(1e-16f, power[i]));
        return db;
    }

    std::optional<Spectrum> Decoder::push(uint8_t byte)
    {
        raw[used++] = byte;
        if (used == 4 && readWord(raw.data()) != magic)
        {
            reset();
            throw std::runtime_error("VRF1-Signatur fehlt");
        }
        if (used != raw.size())
            return {};
        reset();
        return decode(raw);
    }

    Spectrum Decoder::decode(std::span<const uint8_t> bytes)
    {
        if (bytes.size() != packetBytes)
            throw std::invalid_argument("VRF1-Paketlänge");
        auto word = [&](size_t index)
        {
            return readWord(bytes.data() + 4 * index);
        };
        if (word(0) != magic)
            throw std::runtime_error("VRF1-Signatur fehlt");
        auto mode = word(1);
        int flags = mode & 255;
        int frames = flags & 2 ? 64 : 8;
        if ((mode >> 16) != 0x010A || flags > 7 || int((mode >> 8) & 255) != frames)
            throw std::runtime_error("Unbekanntes VRF1-Format");
        Spectrum s{word(2), word(5), word(3) | (uint64_t(word(4)) << 32), frames, flags & 1 ? 2 : 1, bool(flags & 4), {}};
        // Q42 power after FFT normalization by N. Hann's coherent gain is 0.5.
        const float scale = s.rectangular ? 0x1p-42f : 0x1p-40f;
        for (size_t i = 0; i < bins; ++i)
        {
            uint64_t raw;
            std::memcpy(&raw, bytes.data() + 24 + 8 * i, sizeof raw);
            if constexpr (std::endian::native == std::endian::big)
                raw = std::byteswap(raw);
            if (raw >> 48)
                throw std::runtime_error("VRF1-Leistung außerhalb von 48 Bit");
            // The range check guarantees a positive signed conversion. Scaling
            // by a power of two only changes the exponent of the rounded float.
            s.power[i] = static_cast<float>(static_cast<int64_t>(raw)) * scale;
        }
        return s;
    }
} // namespace vrf
