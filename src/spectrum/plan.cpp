#include "plan.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace sa
{
    Trace Plan::edgeGains() const
    {
        // Fixed RX profiles from docs/flatness-rx.csv, sampled every eight bins from Nyquist.
        using Curve = std::array<float, 15>;
        static constexpr Curve direct{
            4.43f, 3.92f, 2.66f, 1.86f, 1.27f, 1.06f, 0.93f, 0.78f, 0.78f, 0.61f, 0.54f, 0.47f, 0.42f, 0.34f, 0.f};
        static constexpr Curve halfband{
            3.02f, 2.97f, 2.61f, 2.15f, 1.60f, 1.21f, 0.71f, 0.48f, 0.26f, 0.17f, 0.08f, 0.03f, 0.00f, 0.00f, 0.f};
        static constexpr Curve cic{3.41f, 3.41f, 2.95f, 2.41f, 1.83f, 1.44f, 1.02f, 0.70f, 0.38f, 0.35f, 0.35f, 0.18f, 0.18f, 0.18f, 0.f};
        static constexpr Curve narrow{
            3.50f, 3.44f, 3.26f, 2.89f, 2.24f, 1.84f, 1.26f, 0.92f, 0.77f, 0.54f, 0.53f, 0.49f, 0.28f, 0.12f, 0.f};
        static constexpr Curve fir{3.19f, 3.12f, 2.95f, 2.73f, 2.45f, 2.12f, 1.84f, 1.59f, 1.25f, 0.93f, 0.79f, 0.54f, 0.50f, 0.36f, 0.f};
        constexpr int edge = 8 * (std::tuple_size_v<Curve> - 1);
        if (flatness == Flatness::Off || steps != 1 || !points || source(0) >= edge)
            return {};
        const auto ddc = std::lround(radio.clock / radio.rate);
        const auto& db = radio.decimate ? fir : ddc == 1 ? direct : ddc <= 4 ? halfband : ddc <= 64 ? cic : narrow;
        Trace gain(vrf::bins, 1.f);
        for (int i = 0; i < edge; ++i)
        {
            const auto value = std::lerp(db[i / 8], db[i / 8 + 1], float(i % 8) / 8);
            gain[i] = std::pow(10.f, value / 10.f);
            if (i)
                gain[vrf::bins - i] = gain[i];
        }
        return gain;
    }

    double Plan::tune(int index) const
    {
        if (steps == 1)
            return radio.center;
        // Align the first retained FFT bin with the centre of its sweep interval.
        return radio.center - actualSpan() / 2 + (first(index) + .5 + 512 - source(index)) * spacing();
    }

    Plan plan(double center, double span, int requestedPoints, double rbwHz, bool rectangular, bool fast, bool withIq, double iqRate,
        double minIq, Flatness flatness)
    {
        if (!(span > 0 && center - span / 2 >= 70e6 && center + span / 2 <= 6e9) || requestedPoints < 0 || requestedPoints > 16384 ||
            !(rbwHz >= 0))
            throw std::invalid_argument("Start und Stop müssen zwischen 70 MHz und 6 GHz liegen.");
        Plan out;
        out.span = span;
        out.flatness = flatness;
        auto& c = out.radio;
        c.center = center;
        c.rectangular = rectangular;
        c.withIq = withIq;
        const double enbw = rectangular ? 1 : 1.5;
        // Do not request millions of retunes for an unattainable RBW on full span.
        const double desired = std::max(double(requestedPoints), rbwHz > 0 ? std::min(16384., span * enbw / rbwHz) : 0.);
        const bool detail = desired > 1024;
        const bool sweep = span > vrf::maxClockHz || detail;
        if (withIq && (sweep || span > 16e6))
            throw std::invalid_argument("Für IQ und Audio Live-Auflösung und höchstens 16 MHz Span wählen.");
        if (withIq && iqRate > 0 && (iqRate < span || iqRate > 16e6 || !vrf::supported(iqRate)))
            throw std::invalid_argument("IQ-Rate muss den Span abdecken. Maximal 16 MS/s.");
        // A 20 MHz sub-band shares the 40 MHz clock with 10/20/40 MHz
        // live views. For large sweeps keep the faster 32 MHz grid.
        const double tileRate = span <= 4 * vrf::maxClockHz ? vrf::maxClockHz / 2 : vrf::clockHz;
        // Scale the internal clock and use power-of-two decimation to keep
        // both halfband stages whenever possible. The extra FIR extends the
        // minimum bandwidth beyond UHD's 512:1 DDC limit.
        const double target = sweep ? std::min(tileRate, span * 1024 / std::max(1024., desired)) : span;
        double bw = std::max(target, 5e6 / 1024);
        if (withIq && iqRate)
        {
            c.rate = iqRate;
            c.decimate = 2 * bw <= c.rate;
        }
        else
        {
            c.decimate = bw * 512 < 5e6 || (withIq && bw < minIq);
            c.rate = std::max(bw * (c.decimate ? 2 : 1), withIq ? minIq : 0.);
            int divisor = 1;
            while (divisor < 512 && c.rate * divisor <= vrf::maxClockHz / 2)
                divisor *= 2;
            c.clock = c.rate * divisor;
        }
        c.longPeak = !fast && !sweep && !withIq && c.bandwidth() >= 4e6;
        double raw = span / out.spacing();
        if (raw < 2)
            throw std::invalid_argument("Span unter zwei Frequenzbins. Span erhöhen oder IQ-Rate senken.");
        out.points = 2 * std::max(1, int(std::round(raw / 2)));
        if (center - out.actualSpan() / 2 < 70e6 || center + out.actualSpan() / 2 > 6e9)
            out.points -= 2;
        if (out.points < 2)
            throw std::invalid_argument("Frequenzbereich zu klein");
        // A guarded sweep uses the exact live bin spacing but acquires
        // overlapping RF windows. Only one inner sideband of each is used.
        if (out.points > 1024 || (flatness == Flatness::Guard && !withIq && out.points > 800))
        {
            out.steps = (out.points + 391) / 392;
            c.longPeak = false;
        }
        return out;
    }
} // namespace sa
