#include "dsp/demod.h"
#include "device/speaker.h"
#include <iostream>
#include <numbers>
#include <stdexcept>
#include <thread>
#include <algorithm>
using namespace audio;

int main(int argc, char** argv)
try
{
    if (argc > 1 && std::string(argv[1]) == "--speaker")
    {
        Speaker device;
        std::vector<float> silence(480);
        for (int i = 0; i < 30; i++)
        {
            device.write(silence, 0);
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        std::cout << "48 kHz mono, silent blocks, drops: " << device.drops() << "\n";
        return device.drops() ? 1 : 0;
    }
    for (auto mode : {Mode::AM, Mode::NFM, Mode::WFM, Mode::PM})
    {
        for (int rate : {384000, 400000, 2000000, 8000000, 30720000})
        {
            Demod demod(mode, rate);
            std::vector<IQ> input(1013);
            std::vector<float> samples, out;
            int n = rate / 10;
            for (int i = 0; i < n;)
            {
                int count = std::min(n - i, int(input.size()));
                for (int k = 0; k < count; k++, i++)
                {
                    double t = 2 * std::numbers::pi * 1000 * i / rate;
                    float a = mode == Mode::AM ? .4f + .16f * float(std::sin(t)) : .4f;
                    double angle = mode == Mode::AM   ? 0.
                                   : mode == Mode::PM ? .5 * std::sin(t)
                                                      : (mode == Mode::NFM ? 3. : 50.) * std::cos(t);
                    input[k] = std::polar(a, float(angle));
                }
                demod.push(std::span(input).first(count), out);
                samples.insert(samples.end(), out.begin(), out.end());
            }
            if (samples.size() < 4799 || samples.size() > 4800)
                throw std::runtime_error("audio sample clock");
            double x = 0, y = 0, power = 0;
            for (int i = 0; i < 2400; i++)
            {
                double t = 2 * std::numbers::pi * i / 48, v = samples[i + 2300];
                x += v * std::cos(t);
                y += v * std::sin(t);
                power += v * v;
            }
            double purity = (x * x + y * y) / (1200 * power);
            std::cout << int(mode) << " " << rate << " Hz, purity " << purity << ", power " << power << "\n";
            if (!(purity > .95 && power > 2))
                throw std::runtime_error("audio recovery");
            demod.reset();
            std::fill(input.begin(), input.end(), IQ{});
            demod.push(input, out);
            for (float v : out)
                if (v != 0)
                    throw std::runtime_error("stale audio");
        }
    }
    auto energy = [](double tone, bool voice, bool gate)
    {
        Demod d(Mode::AM, 2e6);
        d.filters(voice, gate, -20);
        std::vector<IQ> iq(200000);
        for (size_t i = 0; i < iq.size(); i++)
            iq[i] = IQ(float(.01 + .003 * std::sin(2 * std::numbers::pi * tone * i / 2e6)), 0);
        std::vector<float> pcm;
        d.push(iq, pcm);
        double sum = 0;
        for (size_t i = 2000; i < pcm.size(); i++)
            sum += pcm[i] * pcm[i];
        return sum;
    };
    if (energy(1000, true, false) < .8 * energy(1000, false, false) || energy(6000, true, false) > .15 * energy(6000, false, false) ||
        energy(1000, false, true) > 1e-7)
        throw std::runtime_error("audio filters");
    std::cout << "AM/NFM/WFM/PM audio and filters passed\n";
}
catch (const std::exception& e)
{
    std::cerr << e.what() << '\n';
    return 2;
}
