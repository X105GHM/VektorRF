#include "device/fpga.h"
#include <stdexcept>

int main()
{
    for (double rate : {2e6, 4e6, 8e6, 16e6, 32e6})
        for (int flags = 0; flags < 8; ++flags)
        {
            vrf::Config cfg{433.92e6, rate, 28, bool(flags & 1), bool(flags & 2), bool(flags & 4)};
            vrf::Sequence stream(cfg);
            vrf::Spectrum packet{0, 0, 0xFFFFFF00ULL, cfg.groups(), cfg.decimate ? 2 : 1, cfg.rectangular, {}};
            stream.accept(packet);
            ++packet.sequence;
            packet.ticks += uint64_t(packet.frames * 1024 * packet.divisor) * 32000000 / uint64_t(rate);
            for (int i = 0; i < 6; ++i)
            {
                auto bad = packet;
                if (i == 0)
                    bad.ticks++;
                if (i == 1)
                    bad.sequence++;
                if (i == 2)
                    bad.dropped++;
                if (i == 3)
                    bad.frames ^= 72;
                if (i == 4)
                    bad.divisor ^= 3;
                if (i == 5)
                    bad.rectangular = !bad.rectangular;
                try
                {
                    stream.accept(bad);
                    return 1;
                }
                catch (const std::runtime_error&)
                {
                }
            }
            stream.accept(packet);
        }
}
