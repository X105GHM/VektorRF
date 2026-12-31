#include "spectrum/worker.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFileInfo>
#include <QFile>
#include <algorithm>
#include <iostream>

using namespace std::chrono_literals;

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    Worker worker;
    Settings s;
    s.simulation = !app.arguments().contains("--hardware");
    QTemporaryDir dir;
    if (!dir.isValid())
        return 1;
    auto test = [&](int seconds)
    {
        worker.apply(s);
        auto start = std::chrono::steady_clock::now();
        Frame f;
        int frames = 0;
        while (std::chrono::steady_clock::now() - start < 90s)
        {
            std::this_thread::sleep_for(10ms);
            if (!worker.take(f))
                continue;
            if (f.failed)
            {
                std::cerr << f.message.toStdString() << std::endl;
                return false;
            }
            ++frames;
            if (f.done || (!s.sweep && s.capture.isEmpty() && frames >= seconds * 25))
            {
                std::cout << frames << " frames, " << f.samplesPerSec << " IQ/s, " << f.fftPerSec << " FFT/s, " << f.overflows
                          << " overflows, " << f.missing << " lost, " << f.progress << " steps, " << f.message.toStdString() << std::endl;
                if (s.span > 0 && (std::abs((f.high - f.low) - s.span) > s.rate / s.size || std::abs((f.high + f.low) / 2 - s.center) > 1))
                    return false;
                if (s.span > 0 && !s.sweep && f.db.size() != size_t(s.size * s.span / s.rate))
                    return false;
                return !f.db.empty() && f.overflows == 0 && !f.missing && !f.clockErrors &&
                       std::all_of(f.db.begin(), f.db.end(),
                           [](float x)
                           {
                               return std::isfinite(x);
                           }) &&
                       *std::max_element(f.db.begin(), f.db.end()) > -150;
            }
        }
        return false;
    };
    if (!test(s.simulation ? 1 : 10))
        return 2;
    if (s.simulation)
    {
        s.span = 2e6;
        s.analysis.persistence = true;
        if (!test(1))
            return 10;
        s.rate = 4e6;
        if (!test(1))
            return 11;
        s.sweep = true;
        s.span = 15e6;
        if (!test(1))
            return 12;
        s.sweep = false;
        s.analysis.persistence = false;
        s.span = 0;
    }
    s.channel = s.simulation ? 1 : 0;
    s.rate = 2e6;
    s.capture = dir.filePath("capture.cf32");
    if (!test(1) || QFileInfo(s.capture).size() != 4000000)
        return 3;
    QFile capture(s.capture);
    std::vector<IQ> iq(500000);
    if (!capture.open(QIODevice::ReadOnly) || capture.read(reinterpret_cast<char*>(iq.data()), 4000000) != 4000000)
        return 6;
    if (!std::all_of(iq.begin(), iq.end(),
            [](IQ x)
            {
                return std::isfinite(std::norm(x));
            }) ||
        std::all_of(iq.begin(), iq.end(),
            [&](IQ x)
            {
                return x == iq.front();
            }))
        return 7;
    if (s.simulation)
    {
        // Check the generated carrier's complex phase across receive block boundaries.
        for (int i = 16384; i < int(iq.size()); i += 16384)
        {
            IQ expected = IQ(.17f, 0) + std::polar(.06f, float(6.28318530718 * std::remainder(-.19 * i, 1.))) +
                          std::polar(.013f, float(6.28318530718 * std::remainder(.28 * i, 1.)));
            if (std::abs(iq[i] - expected) > .025f)
                return 8;
        }
    }
    s.capture.clear();
    s.channel = 0;
    s.rate = 8e6;
    s.sweep = true;
    if (!test(1))
        return 4;
    s.sweep = false;
    if (!test(1))
        return 5;
    if (s.simulation)
    {
        qputenv("UHD_IMAGES_DIR", dir.path().toUtf8());
        Settings disconnected;
        worker.apply(disconnected);
        Frame failure;
        for (int i = 0; i < 200 && !worker.take(failure); ++i)
            std::this_thread::sleep_for(10ms);
        if (!failure.failed || !failure.db.empty() || !test(1))
            return 9;
    }
    return 0;
}
