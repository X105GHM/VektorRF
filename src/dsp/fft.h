#pragma once
#include <complex>
#include <span>
#include <vector>

using IQ = std::complex<float>;
using Trace = std::vector<float>;
enum class Window
{
    Hann,
    Rectangle,
    Hamming,
    Blackman,
    BlackmanHarris,
    FlatTop,
    Kaiser
};

class FFT
{
public:
    explicit FFT(int size, Window type = Window::Hann);
    ~FFT();
    FFT(const FFT&) = delete;
    FFT& operator=(const FFT&) = delete;
    void accumulate(std::span<const IQ> iq, Trace& maxPower);
    void measure(std::span<const IQ> iq, Trace& power);

    std::span<const float> coefficientsView() const
    {
        return window;
    }

    double enbw() const
    {
        return bandwidth;
    }

    static int autoSize(double rate, Window type, double targetHz);
    static void decibels(Trace& power);

private:
    void execute(std::span<const IQ> iq, size_t output);
    double bandwidth;
    Trace window;
    std::vector<IQ> data;
    struct fftwf_plan_s* plan;
};

struct Sweep
{
    double low, high, rate;
    int steps;
    Sweep(double start, double stop, double sampleRate);
    double center(int step) const;
    void merge(Trace& dest, double tuned, const Trace& db) const;
};
