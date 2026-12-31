#pragma once
#include "device/fpga.h"

namespace sa
{
    enum class Flatness
    {
        Auto,
        Off,
        Guard
    };

    // Live views are a centered slice of one transform. A detail sweep tunes each
    // segment onto the same frequency grid. Every displayed bin is measured once.
    struct Plan
    {
        vrf::Config radio;
        Flatness flatness = Flatness::Auto;
        // Linear power multipliers, empty when all displayed bins are in-band.
        Trace edgeGains() const;
        double span = 0;
        int points = 0, steps = 1;

        double spacing() const
        {
            return radio.bandwidth() / vrf::bins;
        }

        double actualSpan() const
        {
            return points * spacing();
        }

        int first(int index) const
        {
            return int(int64_t(points) * index / steps);
        }

        int length(int index) const
        {
            return first(index + 1) - first(index);
        }

        int source(int index) const
        {
            if (steps == 1)
                return int(vrf::bins) / 2 - length(index) / 2;
            // Never put DC in a stitched trace. Take alternate sidebands with
            // eight guard bins towards the LO and 112 towards the Nyquist edge.
            bool lower = (index % 2 == 0 && index < steps - 1);
            return lower ? 504 - length(index) : 520;
        }

        int guardBins() const
        {
            return steps == 1 ? source(0) : 504 - (points + steps - 1) / steps;
        }

        double tune(int index) const;

        void anchorLO(double hz)
        {
            // An off-center DDC can move an otherwise flat view into the
            // analog edge. Re-center the LO before reaching that region.
            radio.loHz = 0;
            const double margin = hz == radio.center ? 0. : radio.clock * 112 / vrf::bins;
            if (steps == 1 && hz >= 70e6 && hz <= 6e9 && std::abs(radio.center - hz) + radio.rate / 2 + margin <= radio.clock / 2)
                radio.loHz = hz;
        }

        // Keep the running master clock only for exact power-of-two DDC ratios.
        void reuseClock(double current)
        {
            if (!vrf::supported(radio.rate, current))
                return;
            auto d = std::lround(current / radio.rate);
            // Retain at least 2x oversampling ahead of the DDC when possible.
            if (d == 1 && (radio.withIq || radio.clock >= 2 * radio.rate))
                return;
            if ((d & (d - 1)) == 0)
                radio.clock = current;
        }
    };

    Plan plan(double center, double span, int requestedPoints, double rbwHz, bool rectangular, bool fast, bool withIq, double iqRate = 0,
        double minIq = 0, Flatness flatness = Flatness::Auto);
} // namespace sa
