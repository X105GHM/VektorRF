#pragma once
#include "worker.h"
#include <array>

namespace rx
{
    inline constexpr std::array rates{2., 4., 8., 12., 16., 18., 20., 22., 24., 28., 30.72, 32., 36., 40., 48., 50., 56., 61.44};

    struct Profile
    {
        int bits, bytes;
        const char* name;
    };

    inline constexpr std::array profiles{Profile{16, 0, "16 Bit  /  UHD Auto"}, Profile{16, 8176, "16 Bit  /  8176 Byte"},
        Profile{16, 16360, "16 Bit  /  16360 Byte"}, Profile{8, 8176, "8 Bit  /  8176 Byte"}};

    inline bool clean(const Frame& f, double requested, int seconds)
    {
        return !f.failed && !f.settings.simulation && !f.settings.sweep && !f.overflows && !f.missing && !f.clockErrors &&
               f.elapsed >= seconds && std::abs(f.settings.rate - requested) <= 1 && f.processed >= .99 * f.elapsed * requested;
    }

    inline QString name(double rate)
    {
        if (rate < 1.)
            return QString::number(rate * 1e3) + " kS/s";
        return QString::number(rate) + " MS/s";
    }
} // namespace rx
