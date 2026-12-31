#include "network.h"
#include <algorithm>
#include <numbers>
#include <stdexcept>

namespace vna
{
    namespace
    {
        constexpr double tau = 2 * std::numbers::pi;

        bool usable(C v)
        {
            return std::isfinite(v.real()) && std::isfinite(v.imag());
        }

        struct Invalid
        {
        };

        C divide(C a, C b)
        {
            if (std::abs(b) < 1e-10 || !usable(a) || !usable(b))
                throw Invalid{};
            return a / b;
        }

        // m = directivity + tracking * gamma / (1 - match * gamma)
        struct Reflectometer
        {
            C directivity, match, tracking;

            C correct(C reading) const
            {
                auto error = reading - directivity;
                return divide(error, tracking + match * error);
            }
        };
    } // namespace

    bool Book::ready(Port p, Correction mode) const
    {
        auto has = [&](Port q, Standard s)
        {
            return !data[q][s].empty();
        };
        auto osl = [&](Port q)
        {
            return has(q, Open) && has(q, Short) && has(q, Load);
        };
        if (mode == Raw)
            return has(p, Dut);
        if (mode == Local)
            return has(p, Dut) && (p < S11 ? has(p, Through) : osl(p));
        for (auto q : {S21, S12, S11, S22})
            if (!has(q, Dut) || !has(q, Through))
                return false;
        return osl(S11) && osl(S22);
    }

    std::optional<C> Book::value(Port p, size_t i, Correction mode) const
    {
        auto get = [&](Port q, Standard standard)
        {
            const auto& d = data[q][standard];
            if (i >= d.size() || !d[i].valid || !usable(d[i].ratio))
                throw Invalid{};
            return d[i].ratio;
        };
        auto osl = [&](Port q)
        {
            C d = get(q, Load);
            C a = get(q, Open) - d, b = get(q, Short) - d;
            C m = divide(a + b, a - b);
            C tracking = a * (1. - m);
            if (std::abs(tracking) < 1e-6)
                throw Invalid{};
            return Reflectometer{d, m, tracking};
        };
        try
        {
            C raw = get(p, Dut);
            if (mode == Raw)
                return raw;
            if (mode == Local)
            {
                if (p < S11)
                    return divide(raw, get(p, Through));
                return osl(p).correct(raw);
            }
            // Recover incident and outgoing wave columns for both drive directions.
            // Through is ideal and transmission leakage is assumed negligible.
            auto forward = osl(S11), reverse = osl(S22);
            C lf = forward.correct(get(S11, Through)), lr = reverse.correct(get(S22, Through));
            C g1 = forward.correct(get(S11, Dut)), g2 = reverse.correct(get(S22, Dut));
            C f = divide(get(S21, Dut) * (1. - forward.match * g1), get(S21, Through) * (1. - forward.match * lf));
            C r = divide(get(S12, Dut) * (1. - reverse.match * g2), get(S12, Through) * (1. - reverse.match * lr));
            C a = lf * f, b = lr * r;
            Ports numerator{f - g2 * a, r - g1 * b, g1 - r * a, g2 - f * b};
            return divide(numerator[p], 1. - a * b);
        }
        catch (Invalid&)
        {
            return {};
        }
    }

    Curve calculate(const Config& cfg, const Book& book, Port p, Correction mode, Extension p1, Extension p2)
    {
        Curve out(cfg.points);
        auto ext = [&](Extension e, double hz)
        {
            return std::polar(std::pow(10., e.lossDb / 20), tau * hz * e.ns * 1e-9);
        };
        for (int i = 0; i < cfg.points; ++i)
        {
            auto& point = out[i];
            point.hz = cfg.hz(i);
            auto s = book.value(p, i, mode);
            if (!s)
                continue;
            point.s = *s * ext(p == S22 ? p2 : p1, point.hz) * ext(p == S11 ? p1 : p2, point.hz);
            point.valid = usable(point.s);
            if (!point.valid || std::abs(point.s) < 1e-12)
                continue;
            point.phase = std::arg(point.s);
            if (i && std::isfinite(out[i - 1].phase))
                point.phase = out[i - 1].phase + std::remainder(point.phase - out[i - 1].phase, tau);
        }
        for (int i = 0; i < cfg.points; ++i)
        {
            if (!std::isfinite(out[i].phase))
                continue;
            int a = std::max(0, i - 1), b = std::min(cfg.points - 1, i + 1);
            out[i].delayNs = -(out[b].phase - out[a].phase) * 1e9 / (tau * (out[b].hz - out[a].hz));
        }
        return out;
    }

    std::optional<C> Point::impedance() const
    {
        if (!valid || std::abs(1. - s) < 1e-10)
            return {};
        return 50. * (1. + s) / (1. - s);
    }

    double Point::scalar(View v) const
    {
        if (!valid)
            return NAN;
        auto mag = std::abs(s);
        switch (v)
        {
            case Log:
                return 20 * std::log10(std::max(1e-10, mag));
            case Linear:
            case Smith:
            case Polar:
                return mag;
            case Phase:
                return std::isfinite(phase) ? std::arg(s) * 360 / tau : NAN;
            case Unwrapped:
                return phase * 360 / tau;
            case Delay:
                return delayNs;
            case Real:
                return s.real();
            case Imag:
                return s.imag();
            case Vswr:
                return mag < 1 ? (1 + mag) / (1 - mag) : NAN;
            case ReturnLoss:
            case InsertionLoss:
                return -scalar(Log);
            case Impedance:
                if (auto z = impedance())
                    return z->real();
                break;
        }
        return NAN;
    }
} // namespace vna
