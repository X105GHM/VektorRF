// Compare sequential over-the-air measurements. Broadcast content may change.
#include "device/fpga.h"
#include "device/reference.h"
#include "device/radio.h"
#include <QCoreApplication>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace
{
    constexpr int N = 1024, groups = 128;

    struct Profile
    {
        Trace mean = Trace(N);
        int packets = 0;

        bool add(const Trace& db)
        {
            ++packets;
            if (packets > 2)
                for (int i = 0; i < N; ++i)
                    mean[i] += db[i] / groups;
            return packets < groups + 2;
        }
    };

    Profile original(vrf::Config c)
    {
        requireImages();
        char error[512] = {};
        std::unique_ptr<Radio, decltype(&radio_close)> r(radio_open(boardSerial(), 0, error), radio_close);
        if (!r)
            throw std::runtime_error(error);
        if (radio_configure(r.get(), 0, &c.rate, &c.gain, 16) < 0 || radio_tune(r.get(), &c.center) < 0 || radio_start(r.get(), 0) < 0)
            throw std::runtime_error(radio_error(r.get()));
        Profile ref;
        std::vector<IQ> iq(N * 64);
        FFT fft(N);
        double next = -1;
        for (;;)
        {
            double stamp = 0;
            int n = radio_read(r.get(), iq.data(), iq.size(), &stamp);
            if (n != int(iq.size()) || (next >= 0 && std::abs(stamp - next) * c.rate > .5))
                throw std::runtime_error("IQ gap or short read");
            next = stamp + n / c.rate;
            Trace peak(N);
            for (int i = 0; i < 64; i++)
                fft.accumulate(std::span(iq).subspan(i * N, N), peak);
            FFT::decibels(peak);
            if (!ref.add(peak))
                break;
        }
        return ref;
    }
} // namespace
int main(int argc, char** argv)
try
{
    QCoreApplication app(argc, argv);
    if (argc != 2 || app.arguments()[1] != "--hardware")
        return 2;
    vrf::Config c;
    c.center = 98e6;
    auto ref = original(c);
    Profile board;
    vrf::receive(c, {},
        [&](const vrf::Spectrum& s)
        {
            return board.add(s.decibels());
        });
    for (auto* p : {&ref, &board})
    {
        auto peak = std::max_element(p->mean.begin(), p->mean.end());
        std::cout << (p == &ref ? "IQ / FFTW" : "FPGA") << " peak " << (c.center + (int(peak - p->mean.begin()) - N / 2) * c.rate / N)
                  << " Hz at " << *peak << " dBFS\n";
    }
    // Compare the central 80 %, omitting DC and the passband edges.
    double best = -2;
    int lag = 0;
    for (int shift = -8; shift <= 8; shift++)
    {
        double x = 0, y = 0, xx = 0, yy = 0, xy = 0, delta = 0, n = 0;
        for (int i = 103; i < N - 103; i++)
        {
            if (std::abs(i - N / 2) <= 10)
                continue;
            double a = ref.mean[i], b = board.mean[i + shift];
            x += a;
            y += b;
            xx += a * a;
            yy += b * b;
            xy += a * b;
            delta += std::abs(a - b);
            ++n;
        }
        double corr = (n * xy - x * y) / std::sqrt((n * xx - x * x) * (n * yy - y * y));
        if (corr > best)
        {
            best = corr;
            lag = shift;
        }
        if (!shift)
            std::cout << "zero-shift correlation " << corr << ", mean absolute difference " << delta / n << " dB\n";
    }
    std::cout << "best offset " << lag << " bins (correlation " << best << ")\n";
}
catch (const std::exception& e)
{
    std::cerr << e.what() << std::endl;
    return 1;
}
