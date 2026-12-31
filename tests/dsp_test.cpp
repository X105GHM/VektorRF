#include "dsp/fft.h"
#include <algorithm>
#include <numbers>
#include <stdexcept>
#include <iostream>
#include <iomanip>

void check(bool pass)
{
    if (!pass)
        throw std::runtime_error("spectrum mismatch");
}

int main(int argc, char**)
{
    if (argc > 1)
    {
        std::vector<IQ> data(4096);
        Trace power(data.size());
        for (size_t i = 0; i < data.size(); ++i)
            data[i] = {
                float(std::sin(i * .125) * .32 + std::cos(i * .47) * .19), float(std::cos(i * .125) * .32 + std::sin(i * .73) * .21)};
        FFT fft(int(data.size()));
        fft.accumulate(data, power);
        std::cout << std::setprecision(10);
        for (size_t i = 0; i < data.size(); ++i)
            std::cout << data[i].real() << ' ' << data[i].imag() << ' ' << power[i] << '\n';
        return 0;
    }
    for (int n : {1024, 4096, 16384})
    {
        FFT fft(n);
        for (int k : {-317, 0, 205})
        {
            std::vector<IQ> data(n);
            Trace power(n);
            fft.accumulate(data, power);
            check(*std::max_element(power.begin(), power.end()) == 0);
            for (int i = 0; i < n; ++i)
                data[i] = std::polar(.5f, float(2 * std::numbers::pi * k * i / n));
            fft.accumulate(data, power);
            FFT::decibels(power);
            auto it = std::max_element(power.begin(), power.end());
            check(it - power.begin() == n / 2 + k);
            check(std::abs(*it + 6.0206) < .001);
            check(std::abs(it[1] + 12.0412) < .001);
        }
    }
    Sweep sweep(70e6, 6e9, 8e6);
    Trace dest(4096, NAN);
    for (int i = 0; i < sweep.steps; ++i)
        sweep.merge(dest, sweep.center(i), Trace(1024, -35));
    check(std::all_of(dest.begin(), dest.end(),
        [](float p)
        {
            return p == -35;
        }));
}
