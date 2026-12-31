#include "transport/spectrum_packet.h"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>

template <class F> double medianMicros(F callback)
{
    using namespace std::chrono;
    std::array<double, 9> samples{};
    double sum = 0;
    for (double& time : samples)
    {
        auto start = steady_clock::now();
        for (int i = 0; i < 2000; ++i)
            sum += callback(i % vrf::bins);
        time = duration<double, std::micro>(steady_clock::now() - start).count() / 2000;
    }
    if (!std::isfinite(sum))
        throw std::runtime_error("invalid result");
    std::sort(samples.begin(), samples.end());
    return samples[samples.size() / 2];
}

int main(int argc, char** argv)
{
    if (argc != 3)
        return 1;
    std::ifstream input(argv[1], std::ios::binary), result(argv[2], std::ios::binary);
    std::vector<IQ> iq(8 * vrf::bins);
    for (auto& sample : iq)
    {
        int16_t pair[2]{};
        if (!input.read(reinterpret_cast<char*>(pair), sizeof pair))
            return 2;
        sample = IQ(pair[0] / 32768.f, pair[1] / 32768.f);
    }
    std::array<uint8_t, vrf::packetBytes> raw{};
    if (!result.read(reinterpret_cast<char*>(raw.data()), raw.size()))
        return 3;
    auto fpga = vrf::Decoder::decode(raw);
    if (fpga.frames != 8 || fpga.rectangular || fpga.divisor != 1)
        return 4;
    FFT fft(vrf::bins);
    Trace db(vrf::bins);
    auto process = [&](size_t k)
    {
        std::fill(db.begin(), db.end(), 0.f);
        for (size_t i = 0; i < iq.size(); i += vrf::bins)
            fft.accumulate(std::span(iq).subspan(i, vrf::bins), db);
        FFT::decibels(db);
        return db[k];
    };
    auto decoded = fpga.decibels();
    process(0);
    float maxDelta = 0;
    size_t worst = 0;
    for (size_t k = 0; k < vrf::bins; ++k)
    {
        float delta = std::abs(db[k] - decoded[k]);
        if (delta > maxDelta)
        {
            maxDelta = delta;
            worst = k;
        }
    }
    std::cout << "8 x 1024 Hann peak, dBFS, max absolute bin error " << maxDelta << " dB at bin " << worst << " (CPU " << db[worst]
              << ", RTL " << decoded[worst] << ")\n";
    if (maxDelta > .2f)
    {
        std::cerr << "Exceeds the 0.2 dB test threshold. Check input levels and Q42 quantization.\n";
        return 5;
    }
    double host = medianMicros(process);
    double parse = medianMicros(
        [&](size_t k)
        {
            return vrf::Decoder::decode(raw).decibels()[k];
        });
    double linear = medianMicros(
        [&](size_t k)
        {
            return vrf::Decoder::decode(raw).power[k];
        });
    std::cout << "CPU VRF1 -> linear " << linear << " us/group\n";
    std::cout << "CPU IQ -> FFT -> peak " << host << " us/group\n"
              << "CPU VRF1 -> dBFS " << parse << " us/group\n"
              << "Offline host time ratio " << host / parse << ", payload ratio " << (4.0 * iq.size() / raw.size()) << '\n';
}
