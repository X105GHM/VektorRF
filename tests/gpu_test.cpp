#include "dsp/analyzer.h"
#include <iostream>
#include <chrono>
#include <random>
#include <algorithm>
int main()
try
{
    std::vector<IQ> iq(32768);
    std::mt19937 rng(911);
    std::normal_distribution<float> noise(0, .15f);
    for (auto& v : iq)
        v = {noise(rng), noise(rng)};
    for (int n : {1024, 2048, 4096})
    {
        FFT fft(n);
        GpuFft gpu(fft.coefficientsView());
        for (bool overlap : {false, true})
        {
            sa::Options opt;
            opt.overlap = overlap;
            sa::Analyzer cpu(fft, n, 8e6, opt);
            opt.gpu = true;
            sa::Analyzer device(fft, n, 8e6, opt);
            Trace a, b;
            sa::Result x, y;
            for (int i = 0; i < 2; i++)
            {
                cpu.push(iq);
                device.push(iq);
                cpu.read(a, x);
                device.read(b, y);
                if (a.size() != b.size() || x.windows != y.windows || std::abs(x.channelDb - y.channelDb) > 1e-4)
                    return 1;
                for (int k = 0; k < n; k++)
                    if (!(std::abs(a[k] - b[k]) < .001f))
                        return 2;
            }
            auto speed = [&](sa::Analyzer& analyzer)
            {
                auto start = std::chrono::steady_clock::now();
                for (int i = 0; i < 100; i++)
                    analyzer.push(iq);
                auto dt = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
                return iq.size() * 100 / dt / 1e6;
            };
            std::cout << gpu.device() << ", size " << n << ", overlap " << overlap << ", CPU " << speed(cpu) << " MS/s, GPU "
                      << speed(device) << " MS/s\n";
        }
    }
}
catch (const std::exception& e)
{
    std::cerr << e.what() << "\n";
    auto msg = std::string(e.what());
    return (msg == "Keine OpenCL-GPU" || msg == "OpenCL Fehler -1001") ? 77 : 3;
}
