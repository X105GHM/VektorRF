#include "fft.h"
#include <fftw3.h>
#include <algorithm>
#include <numbers>
#include <stdexcept>
#include <bit>

namespace
{
    double bessel0(double x)
    {
        double term = 1, sum = 1;
        for (int k = 1; k <= 24; ++k)
        {
            term *= x * x / (4 * k * k);
            sum += term;
        }
        return sum;
    }

    double coefficients(Trace& window, Window type)
    {
        double sum = 0, squares = 0;
        for (size_t i = 0; i < window.size(); ++i)
        {
            double x = double(i) / window.size(), a = 2 * std::numbers::pi * x;
            double c = std::cos(a), y = 1;
            switch (type)
            {
                case Window::Hann:
                    y = .5 - .5 * c;
                    break;
                case Window::Rectangle:
                    break;
                case Window::Hamming:
                    y = .54 - .46 * c;
                    break;
                case Window::Blackman:
                    y = .42 - .5 * c + .08 * std::cos(2 * a);
                    break;
                case Window::BlackmanHarris:
                    y = .35875 - .48829 * c + .14128 * std::cos(2 * a) - .01168 * std::cos(3 * a);
                    break;
                case Window::FlatTop:
                    y = .21557895 - .41663158 * c + .277263158 * std::cos(2 * a) - .083578947 * std::cos(3 * a) +
                        .006947368 * std::cos(4 * a);
                    break;
                case Window::Kaiser:
                    y = bessel0(8.6 * std::sqrt(4 * x * (1 - x)));
                    break;
            }
            window[i] = float(y);
            sum += y;
            squares += y * y;
        }
        for (float& x : window)
            x = float(x / sum);
        return window.size() * squares / (sum * sum);
    }
} // namespace

int FFT::autoSize(double rate, Window type, double targetHz)
{
    for (int n = 1024; n < 16384; n *= 2)
    {
        Trace w(n);
        if (rate * coefficients(w, type) / n <= targetHz * (1 + 1e-10))
            return n;
    }
    return 16384;
}

FFT::FFT(int n, Window type) : window(n), data(n)
{
    if (n < 2 || !std::has_single_bit(unsigned(n)))
        throw std::invalid_argument("FFT size");
    bandwidth = coefficients(window, type);
    auto* p = reinterpret_cast<fftwf_complex*>(data.data());
    plan = fftwf_plan_dft_1d(n, p, p, FFTW_FORWARD, FFTW_ESTIMATE);
    if (!plan)
        throw std::runtime_error("FFTW plan");
}

FFT::~FFT()
{
    fftwf_destroy_plan(plan);
}

void FFT::execute(std::span<const IQ> iq, size_t output)
{
    const auto n = data.size();
    if (iq.size() != n || output != n)
        throw std::invalid_argument("FFT size");
    for (size_t i = 0; i < n; ++i)
        data[i] = iq[i] * window[i];
    fftwf_execute(plan);
}

void FFT::measure(std::span<const IQ> iq, Trace& power)
{
    execute(iq, power.size());
    const auto n = data.size();
    for (size_t i = 0; i < n; ++i)
        power[i] = std::norm(data[i ^ (n / 2)]);
}

void FFT::accumulate(std::span<const IQ> iq, Trace& power)
{
    execute(iq, power.size());
    const auto n = data.size();
    for (size_t i = 0; i < n; ++i)
        power[i] = std::max(power[i], std::norm(data[i ^ (n / 2)]));
}

void FFT::decibels(Trace& power)
{
    for (float& p : power)
        p = 10 * std::log10(std::max(p, 1e-16f));
}

Sweep::Sweep(double start, double stop, double sampleRate)
    : low(start), high(stop), rate(sampleRate), steps(int(std::ceil((high - low) / (rate * 0.8))))
{
}

double Sweep::center(int step) const
{
    return low + (step + .5) * (high - low) / steps;
}

void Sweep::merge(Trace& dest, double tuned, const Trace& db) const
{
    for (size_t i = db.size() / 10 + 1; i < db.size() - db.size() / 10; ++i)
    {
        double f = tuned + rate * (double(i) / db.size() - .5);
        if (f < low || f >= high)
            continue;
        size_t k = size_t((f - low) / (high - low) * dest.size());
        if (k < dest.size())
            dest[k] = std::fmax(dest[k], db[i]);
    }
}
