#include "pulses.h"
#include <QStringList>
#include <algorithm>
#include <cmath>

namespace pulses
{
    namespace
    {
        struct Profile
        {
            const char* family;
            int bits, shortUs, longUs;
        };

        // Nominal timings only. These families share waveforms with unrelated devices.
        constexpr Profile profiles[] = {
            {"SC226x / EV1527", 24, 464, 1404}, {"x1527 / Chuango", 24, 568, 1704}, {"Silvercrest", 32, 264, 744}};

        bool near(double v, double target, double tolerance = .28)
        {
            return std::abs(v - target) <= tolerance * target;
        }

        struct Centers
        {
            double lo = 0, hi = 0;
        };

        Centers widths(std::vector<int> values)
        {
            if (values.empty())
                return {};
            std::sort(values.begin(), values.end());
            double a = values[values.size() / 10], b = values[values.size() * 9 / 10];
            for (int k = 0; k < 6; k++)
            {
                double left = 0, right = 0;
                int n = 0, m = 0;
                for (auto v : values)
                    if (v <= (a + b) * .5)
                    {
                        left += v;
                        n++;
                    }
                    else
                    {
                        right += v;
                        m++;
                    }
                if (!n || !m)
                    return {};
                a = left / n;
                b = right / m;
            }
            return b >= 1.55 * a ? Centers{a, b} : Centers{};
        }
    } // namespace

    Packet decode(std::vector<Pair> edges)
    {
        Packet packet;
        packet.edges = std::move(edges);
        packet.coding = "Rohpulse";
        if (packet.edges.size() < 8)
            return packet;
        std::vector<int> on, off;
        for (auto p : packet.edges)
        {
            on.push_back(p.highUs);
            if (p.lowUs && p.lowUs < 4000)
                off.push_back(p.lowUs);
        }
        auto hi = widths(on), lo = widths(off);
        bool pwm = hi.lo > 0;
        if (!pwm && !lo.lo)
            return packet;
        auto timing = pwm ? hi : lo;
        bool sync = false;
        // A final short sync pulse followed by a reset gap is not a data bit.
        for (auto& profile : profiles)
        {
            if (pwm && on.size() == size_t(profile.bits + 1) && near(on.back(), hi.lo) && packet.edges.back().lowUs >= 4000 &&
                near(hi.hi, 3 * hi.lo, .2))
                sync = true;
        }
        int valid = 0;
        for (int i = 0; i < int(on.size()) - int(sync); i++)
        {
            auto [high, low] = packet.edges[i];
            double value = pwm ? high : low;
            char bit = near(value, timing.lo) ? '0' : near(value, timing.hi) ? '1' : '?';
            if (pwm && low && low < 4000 && !near(high + low, hi.hi + hi.lo, .27))
                bit = '?';
            packet.bits += bit;
            valid += bit != '?';
        }
        if (valid < .85 * packet.bits.size())
        {
            packet.bits.clear();
            return packet;
        }
        packet.coding = pwm ? "OOK / PWM" : "OOK / PPM";
        for (int i = 0; i + 4 <= packet.bits.size(); i += 4)
        {
            bool ok = false;
            auto nibble = packet.bits.mid(i, 4).toInt(&ok, 2);
            packet.hex += ok ? "0123456789ABCDEF"[nibble] : '?';
        }
        if (pwm && !packet.bits.contains('?'))
        {
            QStringList names;
            for (auto& p : profiles)
                if (packet.bits.size() == p.bits && near(hi.lo, p.shortUs) && near(hi.hi, p.longUs))
                    names << p.family;
            packet.profile = names.join(", ");
        }
        return packet;
    }

    Detector::Detector(std::optional<double> db) : automatic(!db)
    {
        output.threshold = db.value_or(-50);
        threshold = std::pow(10., output.threshold / 10.);
    }

    void Detector::flush()
    {
        if (!burst.empty())
            output.packets.push_back(decode(std::move(burst)));
        burst.clear();
    }

    bool Detector::step(float power)
    {
        if (warmup)
        {
            if (warmup <= 6250)
                floor += power;
            if (--warmup == 0 && automatic)
            {
                threshold = std::clamp(floor / 6250 * 16., 1e-10, .8);
                output.threshold = 10 * std::log10(threshold);
            }
            return false;
        }
        peak = std::max(peak, double(power));
        if (duration)
            ++duration;
        if (high ? power < threshold * .5 : power >= threshold)
        {
            if (++streak == 4)
            {
                if (high)
                    burst.push_back({ticks * 8, 0});
                else
                {
                    if (!burst.empty())
                    {
                        burst.back().lowUs = ticks * 8;
                        if (ticks >= 500)
                            flush();
                    }
                    if (!duration)
                        duration = 1;
                }
                high = !high;
                ticks = 0;
                streak = 0;
            }
        }
        else
            streak = 0;
        ticks = std::min(ticks + 1, 125000);
        if (!duration)
            return false;
        bool limit = duration >= 62500 || burst.size() >= 2048 || output.packets.size() >= 64;
        if (!limit && (high || ticks < 3125))
            return false;
        if (!high && !burst.empty())
            burst.back().lowUs = ticks * 8;
        if (high)
            burst.push_back({ticks * 8, 0});
        flush();
        output.limited = limit;
        output.peak = 10 * std::log10(std::max(peak, 1e-16));
        return true;
    }

    bool Detector::push(std::span<const IQ> iq)
    {
        for (auto z : iq)
        {
            sum += std::norm(z);
            if (++count < 16)
                continue;
            count = 0;
            bool done = step(sum / 16);
            sum = 0;
            if (done)
                return true;
        }
        return false;
    }
} // namespace pulses
