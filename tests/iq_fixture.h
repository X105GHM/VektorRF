#pragma once
#include "spectrum/worker.h"
#include <numbers>
#include <random>
void generate(std::vector<IQ>& iq, const Settings& s, double hz, std::mt19937& rng, long long offset) {
    std::normal_distribution<float> noise(0, .003f);
    const float gain = float(std::pow(10., (s.gain - 28) / 20));
    for (auto& x : iq)
        x = IQ(noise(rng), noise(rng)) * gain;
    if (s.analysis.overlap && !s.sweep) {
        // A 2 ms burst every 50 ms for exercising the mask in the simulator.
        auto period = std::llround(s.rate * .05);
        for (size_t i = 0; i < iq.size(); ++i) {
            long long k = (offset + static_cast<long long>(i)) % period;
            if (k < s.rate * .002)
                iq[i] += std::polar(.3f * gain, float(2 * std::numbers::pi * (k % 8) / 8));
        }
    }
    // Fixed RF sources for a sweep, relative offsets for baseband exercises.
    for (auto [f, a] : {std::pair{433.92e6, .055f},
                        {915e6, .022f},
                        {2437e6, .17f},
                        {5180e6, .08f},
                        {s.center - .19 * s.rate, .06f},
                        {s.center + .28 * s.rate, .013f}}) {
        if (std::abs(f - hz) >= s.rate * .5)
            continue;
        const double cycles = (f - hz) / s.rate;
        auto step = std::polar(1.f, float(2 * std::numbers::pi * cycles));
        IQ z = std::polar(a * gain, float(2 * std::numbers::pi * std::remainder(offset * cycles, 1.)));
        for (auto& x : iq) {
            x += z;
            z *= step;
        }
    }
}
