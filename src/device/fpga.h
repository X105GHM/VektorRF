#pragma once
#include "transport/spectrum_packet.h"
#include <functional>
#include <stop_token>
#include <memory>
#include <cmath>

namespace vrf
{
    inline constexpr double clockHz = 32e6;
    inline constexpr double maxClockHz = 40e6; // rx_clk_mimo_bufr, 25 ns in the routed design

    inline bool supported(double rate, double clock = clockHz)
    {
        if (!(clock >= 5e6 && clock <= maxClockHz && rate >= clock / 512 && rate <= clock))
            return false;
        auto d = std::lround(clock / rate);
        return std::abs(d * rate - clock) < .01 && (d <= 128 || (d <= 256 && d % 2 == 0) || d % 4 == 0);
    }

    struct Config
    {
        double center = 433.92e6, rate = 8e6, gain = 28;
        bool decimate = false, longPeak = true, rectangular = false, withIq = false;
        double clock = clockHz;
        double loHz = 0; // optional fixed analog LO during a digital zoom

        int groups() const
        {
            return longPeak ? 64 : 8;
        }

        double bandwidth() const
        {
            return rate / (decimate ? 2 : 1);
        }

        double packetSeconds() const
        {
            return groups() * bins / bandwidth();
        }
    };

    class Sequence
    {
    public:
        explicit Sequence(Config config);
        void accept(const Spectrum& packet);

    private:
        Config cfg;
        uint64_t step, nextTick = 0;
        uint32_t seq = 0;
        bool started = false;
    };

    // One callback per complete, validated spectrum. False stops reception.
    using Sink = std::function<bool(const Spectrum&)>;
    using StreamSink = std::function<bool(const Spectrum&, std::span<const IQ>)>;

    class Receiver
    {
    public:
        Receiver();
        ~Receiver();
        double clock() const;
        void stream(Config config, const std::function<bool()>& active, const StreamSink& sink, bool single = false);

    private:
        struct State;
        std::unique_ptr<State> state;
    };

    void receive(Config config, std::stop_token stop, const Sink& onPacket);
} // namespace vrf
