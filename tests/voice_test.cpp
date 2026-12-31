#include "dsp/demod.h"
#include <codec2/freedv_api.h>
#include <QCoreApplication>
#include <QFile>
#include <QThread>
#include <numbers>
#include <iostream>
#include <algorithm>
#include <stdexcept>
using namespace audio;

static void filters()
{
    auto level = [](Mode mode, int width, int offset)
    {
        Demod demod(mode, 384000, width);
        std::vector<IQ> iq(38400);
        for (size_t i = 0; i < iq.size(); i++)
            iq[i] = std::polar(.1f, float(2 * std::numbers::pi * offset * i / 384000));
        std::vector<float> pcm;
        demod.push(iq, pcm);
        if (pcm.size() != 4800)
            throw std::runtime_error("analog output rate");
        return demod.levelDb();
    };
    for (auto mode : {Mode::USB, Mode::LSB})
    {
        int f = mode == Mode::USB ? 1500 : -1500;
        if (level(mode, 2700, f) < -21 || level(mode, 2700, -f) > -70)
            throw std::runtime_error("sideband");
    }
    for (auto mode : {Mode::Air, Mode::PMR, Mode::Marine})
    {
        double wide = level(mode, 25000, 9000), narrow = level(mode, 12500, 9000);
        std::cout << modes[int(mode)].id << " 9 kHz: " << wide << " / " << narrow << " dBFS" << std::endl;
        if (wide < -21 || narrow > -70)
            throw std::runtime_error("channel selectivity");
    }
}

static void freeDV(Mode m)
{
    // Generate codec frames in memory. No radio or audio device is opened.
    std::unique_ptr<freedv, decltype(&freedv_close)> codec(
        freedv_open(m == Mode::FreeDV1600 ? FREEDV_MODE_1600 : FREEDV_MODE_700D), freedv_close);
    if (!codec)
        throw std::runtime_error("FreeDV");
    auto* tx = codec.get();
    Demod rx(m, 384000);
    std::vector<short> speech(freedv_get_n_speech_samples(tx)), base(freedv_get_n_tx_modem_samples(tx));
    std::vector<IQ> iq(base.size() * 48);
    std::vector<float> pcm;
    int total = 0, sample = 0;
    for (int frame = 0; frame < 32; frame++)
    {
        for (auto& x : speech)
            x = short(7000 * std::sin(2 * std::numbers::pi * 450 * sample++ / 8000));
        freedv_tx(tx, base.data(), speech.data());
        for (size_t i = 0; i < iq.size(); i++)
            iq[i] = {base[i / 48] / 32768.f, 0};
        rx.push(iq, pcm);
        if (rx.synced())
            for (float x : pcm)
                if (std::abs(x) > 1e-5)
                    total++;
    }
    std::cout << modes[int(m)].id << " nonzero samples " << total << std::endl;
    if (total < 4800)
        throw std::runtime_error("FreeDV loopback");
}

static int fixture(Mode m, QString file)
{
    Demod rx(m, channelRate(m) * 8);
    QFile source(file);
    if (!source.open(QIODevice::ReadOnly))
        throw std::runtime_error("missing IQ fixture");
    auto data = source.readAll();
    std::vector<float> pcm;
    std::vector<IQ> iq(8192);
    int total = 0;
    for (qsizetype i = 0; i < data.size() / 2 + 48000; i += 1024)
    {
        for (int j = 0; j < 1024; j++)
        {
            auto k = (i + j) * 2;
            auto sample = [&](qsizetype p)
            {
                return p < data.size() ? (uint8_t(data[p]) - 127.5f) / 128.f : 0.f;
            };
            std::fill_n(iq.begin() + 8 * j, 8, IQ(sample(k), sample(k + 1)));
        }
        rx.push(iq, pcm);
        for (float x : pcm)
            if (std::abs(x) > 1e-6f)
                ++total;
        QThread::msleep(3);
    }
    std::cout << modes[int(m)].id << " nonzero samples " << total << std::endl;
    return total;
}

int main(int argc, char** argv)
try
{
    QCoreApplication app(argc, argv);
    if (argc == 3)
    {
        for (int i = 0; i < int(modes.size()); i++)
            if (modes[i].id == app.arguments()[1])
                return fixture(Mode(i), app.arguments()[2]) > 0 ? 0 : 3;
        return 2;
    }
    filters();
    freeDV(Mode::FreeDV1600);
    freeDV(Mode::FreeDV700D);
    return 0;
}
catch (const std::exception& e)
{
    std::cerr << e.what() << std::endl;
    return 1;
}
