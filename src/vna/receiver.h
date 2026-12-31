#pragma once
#include "network.h"
#include "device/radio.h"
#include <memory>

namespace vna
{
    class Receiver
    {
        std::unique_ptr<Radio, decltype(&radio_close)> radio{nullptr, radio_close};
        Config config;
        double timestamp = 0;

    public:
        double latency = 0;

        void close()
        {
            radio.reset();
            timestamp = 0;
        }

        double time() const
        {
            return timestamp;
        }

        SweepData read(const Config& cfg);
    };
} // namespace vna
