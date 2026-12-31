#include "transport/spectrum_packet.h"
#include <algorithm>
#include <iostream>
#include <fstream>
#include <stdexcept>

void check(bool ok)
{
    if (!ok)
        throw std::runtime_error("VRF1 regression");
}

int main(int argc, char** argv)
{
    vrf::Decoder d;
    std::array<uint8_t, vrf::packetBytes> test{};
    test[0] = 'V';
    test[1] = 'R';
    test[2] = 'F';
    test[3] = '1';
    test[5] = 8;
    test[6] = 10;
    test[7] = 1;
    test[8] = 42;
    test[12] = 4;
    test[16] = 2;
    test[24 + 5] = 1; // 2^40 = 0 dBFS with Hann
    for (int k = 0; k < 6; ++k)
    {
        auto buf = test;
        if (k == 1)
            buf[4] = 4;
        if (k == 2)
            buf[0] = 0;
        if (k == 3)
            buf[7] = 2;
        if (k == 4)
            buf[5] = 64;
        if (k == 5)
            buf[30] = 1;
        bool rejected = false;
        try
        {
            for (auto byte : buf)
            {
                auto p = d.push(byte);
                if (!p)
                    continue;
                check(p->sequence == 42 && p->ticks == 0x200000004ULL);
                check(p->power.front() == (k == 1 ? .25f : 1.f) && p->power.back() == 0);
                check(std::abs(p->decibels().front() + (k == 1 ? 6.0206 : 0)) < .001);
                check(p->decibels().back() == -160);
            }
        }
        catch (const std::runtime_error&)
        {
            if (k < 2)
                throw;
            rejected = true;
        }
        check(rejected == (k >= 2) && !d.pending());
    }
    // Every Q42 bit position, including a one-LSB signal and a full 48-bit word.
    test[4] = 4;
    for (size_t i = 0; i < vrf::bins; ++i)
    {
        uint64_t raw = (uint64_t(1) << (1 + i % 48)) - 1;
        for (int j = 0; j < 6; j++)
            test[24 + i * 8 + j] = uint8_t(raw >> (8 * j));
    }
    auto packet = vrf::Decoder::decode(test);
    auto displayed = packet.decibels();
    for (size_t i = 0; i < vrf::bins; ++i)
    {
        uint64_t raw = (uint64_t(1) << (1 + i % 48)) - 1;
        double power = std::ldexp(double(raw), -42);
        check(packet.power[i] == float(power));
        check(std::abs(displayed[i] - 10 * std::log10(power)) < .00002);
    }
    if (argc == 2)
    {
        std::ifstream input(argv[1], std::ios::binary);
        int count = 0, modes = 0;
        char c;
        while (input.get(c))
        {
            auto p = d.push(uint8_t(c));
            if (!p)
                continue;
            auto db = p->decibels();
            auto peak = std::max_element(db.begin(), db.end());
            std::cout << "Seq " << p->sequence << ", ticks " << p->ticks << ", drops " << p->dropped << ", peak " << peak - db.begin()
                      << ", " << *peak << " dBFS\n";
            if (count == 0)
                check(peak - db.begin() == 585 && std::abs(*peak + 6.0206) < .003);
            if (count == 1)
                check(p->sequence == 2 && p->dropped == 1);
            int flags = (p->divisor == 2 ? 1 : 0) | (p->frames == 64 ? 2 : 0) | (p->rectangular ? 4 : 0);
            modes |= 1 << flags;
            ++count;
        }
        check(count == 10 && modes == 255 && !d.pending());
    }
}
