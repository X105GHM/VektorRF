#pragma once
#include "dsp/fft.h"
#include <array>
#include <cstdint>
#include <optional>
#include <span>

namespace vrf
{
    inline constexpr uint32_t magic = 0x31465256;
    inline constexpr size_t bins = 1024, packetBytes = (6 + 2 * bins) * 4;

    struct Spectrum
    {
        uint32_t sequence, dropped;
        uint64_t ticks;
        int frames, divisor;
        bool rectangular;
        // Retain normalized linear power until a trace is actually displayed.
        std::array<float, bins> power;
        Trace decibels() const;
    };

    // Input consists of little-endian 32-bit words from the RX framer, before conversion
    // to normalized float samples. Feed any chunk size and keep state across USB transfers.
    class Decoder
    {
    public:
        std::optional<Spectrum> push(uint8_t byte);
        static Spectrum decode(std::span<const uint8_t> bytes);

        size_t pending() const
        {
            return used;
        }

        void reset()
        {
            used = 0;
        }

    private:
        std::array<uint8_t, packetBytes> raw{};
        size_t used = 0;
    };
} // namespace vrf
