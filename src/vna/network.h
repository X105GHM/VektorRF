#pragma once
#include "dsp/fft.h"
#include <array>
#include <optional>

namespace vna
{
    using C = std::complex<double>;
    using Ports = std::array<C, 4>; // 21, 12, 11, 22

    enum Port
    {
        S21,
        S12,
        S11,
        S22
    };

    enum Standard
    {
        Dut,
        Through,
        Open,
        Short,
        Load
    };

    enum Correction
    {
        Raw,
        Local,
        Solt
    };

    enum View
    {
        Log,
        Linear,
        Phase,
        Unwrapped,
        Delay,
        Smith,
        Polar,
        Real,
        Imag,
        Vswr,
        ReturnLoss,
        InsertionLoss,
        Impedance
    };

    struct Config
    {
        double center = 2437e6;
        int points = 257, averages = 16, gain = 10;
        bool simulation = true;

        int size() const
        {
            return (points - 1) * 4;
        }

        double rate() const
        {
            return simulation ? 200e6 : 2e6;
        }

        double step() const
        {
            return rate() / size();
        }

        double hz(int i) const
        {
            return center + (i - (points - 1) / 2) * step();
        }

        bool operator==(const Config&) const = default;
    };

    struct Sample
    {
        C ratio{};
        double coherence = 0, refDb = -160;
        bool valid = false;
    };

    using SweepData = std::vector<Sample>;

    struct Extension
    {
        double ns = 0, lossDb = 0;
    };

    struct Book
    {
        std::array<std::array<SweepData, 5>, 4> data;
        bool ready(Port p, Correction mode) const;
        std::optional<C> value(Port p, size_t i, Correction mode) const;
    };

    struct Point
    {
        double hz = 0, phase = NAN, delayNs = NAN;
        C s{};
        bool valid = false;
        double scalar(View view) const;
        std::optional<C> impedance() const;
    };

    using Curve = std::vector<Point>;
    Curve calculate(const Config&, const Book&, Port, Correction, Extension port1 = {}, Extension port2 = {});
    SweepData correlate(const Config&, std::span<const IQ> reference, std::span<const IQ> response);
    Ports model(double hz, double center);
    SweepData simulate(const Config&, Port, Standard);
} // namespace vna
