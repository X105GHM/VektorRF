// Opt-in RX only. Estimate the roll-off relative to the inner passband.
// The RF environment changes between runs. Never derive gain from one live trace.
#include "device/fpga.h"
#include <QCoreApplication>
#include <algorithm>
#include <iostream>
#include <iomanip>

namespace
{
    double median(std::vector<double> x)
    {
        std::ranges::sort(x);
        return .5 * (x[x.size() / 2] + x[(x.size() - 1) / 2]);
    }

    constexpr int knots = 15;
    using Profile = std::array<double, knots>;

    Profile readProfile(vrf::Receiver& rx, vrf::Config c)
    {
        std::array<double, vrf::bins> power{};
        const int count = std::clamp(int(.08 / c.packetSeconds()), 6, 100);
        int packets = 0;
        rx.stream(
            c,
            []
            {
                return true;
            },
            [&](const vrf::Spectrum& packet, std::span<const IQ>)
            {
                if (++packets > 1)
                    for (size_t i = 0; i < power.size(); ++i)
                        power[i] += packet.power[i];
                return packets <= count;
            });
        auto band = [&](int from, int to)
        {
            std::vector<double> values;
            for (int d = from; d < to; ++d)
            {
                values.push_back(power[d]);
                if (d)
                    values.push_back(power[vrf::bins - d]);
            }
            auto p = median(values) / count;
            if (!(p > 1e-14 && p < .1))
                throw std::runtime_error("invalid reference level");
            return 10 * std::log10(p);
        };
        Profile result{};
        const auto reference = band(112, 176);
        for (int k = 0; k < knots; k++)
            result[k] = reference - band(std::max(0, k * 8 - 4), k * 8 + 4);
        return result;
    }
} // namespace

int main(int argc, char** argv)
try
{
    QCoreApplication app(argc, argv);
    if (!app.arguments().contains("--hardware"))
        return 2;
    vrf::Receiver rx;
    std::cout << std::fixed << std::setprecision(2);
    for (int div : {1, 2, 4, 8, 16, 32, 64, -2, -16, 128, 256, 512})
    {
        if (app.arguments().contains("--slow") && div > 0 && div < 128)
            continue;
        vrf::Config c;
        c.clock = 32e6;
        c.rate = c.clock / std::abs(div);
        c.longPeak = false;
        c.decimate = div < 0;
        std::array<std::vector<double>, knots> samples;
        for (double mhz : {220., 385., 610., 1120., 1420., 1960., 2560., 3260., 4730.})
        {
            c.center = mhz * 1e6;
            auto p = readProfile(rx, c);
            for (int k = 0; k < knots; ++k)
                samples[k].push_back(p[k]);
        }
        std::cout << "DDC " << div;
        for (const auto& bin : samples)
            std::cout << " " << median(bin);
        std::cout << std::endl;
    }
}
catch (const std::exception& e)
{
    std::cerr << e.what() << std::endl;
    return 1;
}
