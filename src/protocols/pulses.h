#pragma once
#include "dsp/fft.h"
#include <QString>
#include <optional>

namespace pulses
{
    struct Pair
    {
        int highUs = 0, lowUs = 0;
    };

    struct Packet
    {
        std::vector<Pair> edges;
        QString coding, bits, hex, profile;
    };

    struct Capture
    {
        std::vector<Packet> packets;
        double threshold = -50;
        double peak = -160;
        bool limited = false;
    };

    Packet decode(std::vector<Pair> edges);

    class Detector
    {
    public:
        // 2 MS/s. A missing threshold uses the first 60 ms as a noise reference.
        explicit Detector(std::optional<double> db = {});
        bool push(std::span<const IQ> iq);

        const Capture& result() const
        {
            return output;
        }

        bool ready() const
        {
            return warmup == 0;
        }

        bool triggered() const
        {
            return duration > 0;
        }

    private:
        Capture output;
        bool high = false, automatic;
        int warmup = 7500, ticks = 0, streak = 0, count = 0, duration = 0;
        float sum = 0;
        double floor = 0, threshold = 0, peak = 0;
        std::vector<Pair> burst;
        void flush();
        bool step(float power);
    };
} // namespace pulses
