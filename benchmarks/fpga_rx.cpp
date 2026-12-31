#include "device/fpga.h"
#include <QCoreApplication>
#include <chrono>
#include <iostream>

int main(int argc, char** argv)
try
{
    QCoreApplication app(argc, argv);
    auto a = app.arguments();
    if (a.size() != 4 || a[1] != "--hardware")
        return 2;
    vrf::Config c;
    c.rate = a[2].toDouble() * 1e6;
    if (c.rate > vrf::clockHz)
        c.clock = c.rate;
    if (c.rate == 40e6)
        c.center = 2400e6;
    double seconds = a[3].toDouble();
    if (!(seconds >= 1 && seconds <= 600))
        return 2;
    using Clock = std::chrono::steady_clock;
    Clock::time_point start;
    long long packets = 0;
    double elapsed = 0;
    vrf::receive(c, {},
        [&](const vrf::Spectrum& s)
        {
            if (!packets)
                start = Clock::now();
            ++packets;
            elapsed = std::chrono::duration<double>(Clock::now() - start).count();
            if (packets == 1 || packets % 10000 == 0)
                std::cout << "seq " << s.sequence << " ticks " << s.ticks << std::endl;
            return elapsed < seconds;
        });
    std::cout << packets << " checked packets, " << elapsed << " s, " << (packets - 1) * vrf::packetBytes / elapsed / 1e6
              << " MB/s VRF1 payload, " << (packets - 1) * c.packetSeconds() * c.rate / elapsed / 1e6 << " MS/s, 0 gaps" << std::endl;
}
catch (const std::exception& e)
{
    std::cerr << e.what() << std::endl;
    return 1;
}
