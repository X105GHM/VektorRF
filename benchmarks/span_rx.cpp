// Opt-in RX test. FFTW is an independent reference for the same IQ samples.
#include "spectrum/worker.h"
#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <iostream>
#include <iomanip>
#include <numeric>
#include <stdexcept>

using namespace std::chrono_literals;

namespace
{
    void measure(Worker& worker, double span, int points = 0, bool trigger = false)
    {
        Settings s;
        s.center = span > 60e6 ? 3035e6 : 100e6;
        s.span = span;
        s.analysis.trigger = trigger;
        s.analysis.thresholdDb = -130;
        s.analysis.widthHz = std::min(span, 1e6);
        s.view = sa::plan(s.center, span, points, 0, false, false, trigger);
        worker.apply(s);
        auto start = std::chrono::steady_clock::now();
        Frame f;
        while (std::chrono::steady_clock::now() - start < 90s)
        {
            std::this_thread::sleep_for(10ms);
            if (!worker.take(f))
                continue;
            if (f.failed)
                throw std::runtime_error(f.message.toStdString());
            if (!f.done && (trigger || s.view.steps > 1 || f.elapsed < .6))
                continue;
            if (int(f.db.size()) != s.view.points || std::abs(f.high - f.low - span) > s.view.spacing() + 1e-5 ||
                !std::ranges::all_of(f.db,
                    [](float x)
                    {
                        return std::isfinite(x);
                    }) ||
                *std::ranges::max_element(f.db) <= -150 || (trigger && !f.analysis.event))
                throw std::runtime_error("invalid trace or missing IQ");
            std::cout << span << " Hz: " << f.db.size() << " bins, " << s.view.spacing() << " Hz/bin, " << f.steps << " tunes, "
                      << f.elapsed << " s, trigger=" << trigger << std::endl;
            return;
        }
        throw std::runtime_error("RX timeout");
    }

    // Inspect the same frequency range across wheel zooms. Capture only
    // spectrum statistics, never raw samples or decoded content.
    void zoomSpans(bool anchor, bool compareLO)
    {
        Worker worker;
        std::cout << std::setprecision(9);
        auto inspect = [&](double center, double span)
        {
            Settings s;
            s.center = center;
            s.span = span;
            s.view = sa::plan(center, span, 0, 0, false, false, false);
            if (anchor)
                s.view.anchorLO(342.5e6);
            s.repeatSweep = s.view.steps > 1;
            worker.apply(s);
            auto start = std::chrono::steady_clock::now();
            Frame f;
            int frames = 0;
            Trace peak(s.view.points, -160), mean(s.view.points);
            while (true)
            {
                if (std::chrono::steady_clock::now() - start > 20s)
                    throw std::runtime_error("zoom timeout");
                std::this_thread::sleep_for(5ms);
                if (!worker.take(f))
                    continue;
                if (f.failed)
                    throw std::runtime_error(f.message.toStdString());
                if (f.done)
                    throw std::runtime_error("unexpected hold");
                if (f.steps > 1 && f.progress != f.steps)
                    continue;
                if (f.db.size() != peak.size() || std::abs((f.high + f.low) / 2 - center) > 1 ||
                    std::abs(f.high - f.low - span) > s.view.spacing() + 1e-4)
                    throw std::runtime_error("zoom grid");
                for (size_t i = 0; i < peak.size(); i++)
                {
                    if (!std::isfinite(f.db[i]))
                        throw std::runtime_error("invalid level");
                    peak[i] = std::max(peak[i], f.db[i]);
                    mean[i] += f.db[i];
                }
                if (++frames >= 4 && f.elapsed >= 1.2)
                    break;
            }
            for (auto& level : mean)
                level /= frames;
            auto sorted = mean;
            std::ranges::sort(sorted);
            std::cout << "view " << center / 1e6 << " MHz " << span / 1e6 << " MHz clock " << f.settings.view.radio.clock / 1e6 << " floor "
                      << sorted[mean.size() / 2] << " max " << sorted.back() << " frames " << frames;
            for (int k = 0; k < 6; k++)
            {
                int i = int(std::max_element(mean.begin(), mean.end()) - mean.begin());
                std::cout << " | " << (f.low + (i + (f.steps > 1 ? .5 : 0)) * s.view.spacing()) / 1e6 << "/" << int(mean[i]) << "/"
                          << int(peak[i]);
                std::fill(mean.begin() + std::max(0, i - 4), mean.begin() + std::min(int(mean.size()), i + 5), -200.f);
            }
            std::cout << std::endl;
        };
        if (compareLO)
        {
            for (double lo : {342.5, 342.625, 342.75, 342.875, 343., 343.125, 343.25, 343.375, 343.5, 342.5})
                inspect(lo * 1e6, 17.5e6);
            for (double center : {342.5, 340.25, 339.125, 338.5625, 338.28125, 338.140625, 338.0703125})
                inspect(center * 1e6, (center - 338.) * 35e6 / 4.5);
            return;
        }
        if (anchor)
        {
            for (double lo : {342.5, 340.25, 339.125, 338.5625, 338.28125, 338.140625, 338.0703125})
            {
                double bw = (lo - 338.) * 35 / 4.5;
                inspect(lo * 1e6, bw * 1e6);
            }
            for (double lo : {340., 341., 342., 342.5, 343., 344., 345.})
                inspect(lo * 1e6, 17.5e6);
            return;
        }
        for (double width : {70., 40., 35., 17.5, 8.75, 4.375, 2.1875, 1.09375, .546875, 8.75, 17.5, 35., 70., 35.})
            inspect(342.5e6, width * 1e6);
        for (double center : {325., 330., 335., 340., 345., 350., 355., 360.})
            for (double width : {35., 17.5, 8.75})
                inspect(center * 1e6, width * 1e6);
    }

    void wideSpans()
    {
        Worker worker;
        Settings s;
        s.center = 2400e6;
        for (double span : {40e6, 20e6, 10e6, 40e6, 80e6, 40e6, 80e6, 40e6})
        {
            s.span = span;
            s.view = sa::plan(s.center, span, 0, 0, false, false, false);
            s.repeatSweep = true;
            const auto start = std::chrono::steady_clock::now();
            worker.apply(s);
            Frame f;
            int frames = 0;
            for (;;)
            {
                std::this_thread::sleep_for(5ms);
                auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
                if (elapsed > 20.)
                    throw std::runtime_error("wide span timeout");
                if (!worker.take(f))
                    continue;
                if (f.failed)
                    throw std::runtime_error(f.message.toStdString());
                if (f.done)
                    throw std::runtime_error("unexpected hold");
                if (f.steps > 1 && f.progress != f.steps)
                    continue;
                if (f.low != s.center - span / 2 || f.high != s.center + span / 2 ||
                    !std::ranges::all_of(f.db,
                        [](float x)
                        {
                            return std::isfinite(x);
                        }))
                    throw std::runtime_error("invalid spectrum");
                if (!frames++)
                    std::cout << span / 1e6 << " MHz: first complete trace after " << elapsed * 1000 << " ms, clock "
                              << f.settings.view.radio.clock / 1e6 << " MHz" << std::endl;
                if (frames >= 10)
                {
                    std::cout << frames << " traces in " << elapsed << " s, sweep " << f.pass << std::endl;
                    break;
                }
            }
        }
    }

    void switches()
    {
        QTemporaryDir dir;
        if (!dir.isValid())
            throw std::runtime_error("temp directory");
        Worker worker;
        Settings s;
        s.center = 100e6;
        s.span = s.rate = 8e6;
        for (int i = 0; i < 20; i++)
        {
            const bool rec = i % 2;
            s.view = sa::plan(s.center, s.span, 0, 0, false, false, rec);
            const auto path = dir.filePath(QString::number(i) + ".cf32");
            if (rec)
                worker.recorder.begin(path, s);
            worker.apply(s);
            auto start = std::chrono::steady_clock::now();
            Frame f;
            for (;;)
            {
                if (std::chrono::steady_clock::now() - start > 20s)
                    throw std::runtime_error("restart timeout");
                std::this_thread::sleep_for(10ms);
                if (!worker.take(f))
                    continue;
                if (f.failed)
                    throw std::runtime_error(f.message.toStdString());
                if (f.elapsed > .15)
                    break;
            }
            if (rec)
            {
                if (!worker.recorder.finish().isEmpty())
                    throw std::runtime_error("REC error");
                QFile json(path + ".json");
                if (!json.open(QIODevice::ReadOnly))
                    throw std::runtime_error("metadata missing");
                auto data = QJsonDocument::fromJson(json.readAll()).object();
                auto count = data["samples"].toInteger();
                if (count <= 0 || count % 8192 || data["rate_sps"].toDouble() != s.rate || QFile(path).size() != count * 8 ||
                    !data["error"].toString().isEmpty())
                    throw std::runtime_error("invalid recording");
            }
            std::cout << "restart " << i << " REC " << rec << " OK" << std::endl;
        }
    }

    void compare(vrf::Receiver& device, double rate, bool rectangular)
    {
        auto c = sa::plan(100e6, rate, 0, 0, rectangular, false, true).radio;
        constexpr int n = vrf::bins, count = 64;
        FFT fft(n, rectangular ? Window::Rectangle : Window::Hann);
        std::vector<IQ> raw;
        std::vector<Trace> measured;
        raw.reserve(n * c.groups() * count);
        device.stream(
            c,
            []
            {
                return true;
            },
            [&](const vrf::Spectrum& packet, std::span<const IQ> iq)
            {
                if (iq.size() != n * c.groups())
                    throw std::runtime_error("short IQ");
                raw.insert(raw.end(), iq.begin(), iq.end());
                measured.push_back(packet.decibels());
                return measured.size() < count;
            });
        double error = 0;
        int bins = 0;
        size_t offset = 0;
        for (auto& db : measured)
        {
            Trace peak(n);
            for (int k = 0; k < c.groups(); k++, offset += n)
                fft.accumulate(std::span(raw).subspan(offset, n), peak);
            FFT::decibels(peak);
            for (int i = 0; i < n; ++i)
                if (peak[i] > -100)
                {
                    error += std::abs(peak[i] - db[i]);
                    ++bins;
                }
        }
        std::cout << rate << " IQ/s, rectangle=" << rectangular << ", " << bins << " bins, MAE " << error / bins << " dB" << std::endl;
        if (bins < 100 || !(error / bins < .5))
            throw std::runtime_error("IQ and FPGA spectrum disagree");
    }
} // namespace
int main(int argc, char** argv)
try
{
    QCoreApplication app(argc, argv);
    if (!app.arguments().contains("--hardware"))
        return 2;
    if (app.arguments().contains("--zoom"))
        zoomSpans(app.arguments().contains("--anchor"), app.arguments().contains("--lo"));
    else if (app.arguments().contains("--wide"))
        wideSpans();
    else if (app.arguments().contains("--switches"))
        switches();
    else if (app.arguments().contains("--mixed"))
    {
        vrf::Receiver device;
        compare(device, 2e6, false);
        compare(device, 16e6, true);
    }
    else
    {
        Worker worker;
        for (double span : {10e6, 200e3, 25e3, 5e3, 1e3, 2e6, 32e6})
            measure(worker, span);
        measure(worker, 10e6, 4096);
        measure(worker, 5930e6);
        measure(worker, 2e6, 0, true);
        measure(worker, 10e6);
    }
}
catch (const std::exception& e)
{
    std::cerr << e.what() << std::endl;
    return 1;
}
