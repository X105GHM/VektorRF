#include "spectrum/worker.h"
#include "spectrum/calibration.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <chrono>
#include <iostream>
#include <algorithm>
using namespace std::chrono_literals;

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    {
        QTemporaryDir tmp;
        if (!tmp.isValid())
            return 7;
        QSettings prefs(tmp.filePath("cal.ini"), QSettings::IniFormat);
        Frame test;
        test.analysis.channelValid = true;
        auto key = sa::calibrationKey(test);
        if (key.isEmpty() || sa::calibratedDbm(prefs, key, -42))
            return 8;
        prefs.setValue(key, -60. - (-42.));
        if (sa::calibratedDbm(prefs, key, -40) != -58.)
            return 9;
        test.settings.gain++;
        if (sa::calibratedDbm(prefs, sa::calibrationKey(test), -42))
            return 10;
        test.settings.gain--;
        test.settings.view = sa::plan(test.settings.center, 8e6, 0, 0, false, false, false);
        const auto raw = sa::calibrationKey(test);
        test.edgeBoostDb = 3.02;
        if (raw.isEmpty() || raw == sa::calibrationKey(test))
            return 13;
        test.settings.simulation = true;
        if (!sa::calibrationKey(test).isEmpty())
            return 11;
        test.settings.simulation = false;
        test.overflows = 1;
        if (!sa::calibrationKey(test).isEmpty())
            return 12;
    }
    Settings options;
    options.simulation = !app.arguments().contains("--hardware");
    auto& a = options.analysis;
    a.overlap = options.simulation;
    a.persistence = true;
    a.offsetHz = 1e6;
    a.widthHz = 250e3;
    a.vbwHz = 30;
    a.detector = sa::Detector::RMS;
    a.mode = sa::Mode::Average;
    Frame f;
    {
        Worker worker;
        for (bool trigger : {false, true}) {
            a.trigger = trigger;
            // Accept noise on the physical input. The simulated burst must cross -18 dBFS.
            a.thresholdDb = options.simulation ? -18 : -140;
            worker.apply(options);
            auto deadline = std::chrono::steady_clock::now() + 30s;
            bool complete = false;
            while (std::chrono::steady_clock::now() < deadline) {
                std::this_thread::sleep_for(10ms);
                if (!worker.take(f))
                    continue;
                if (f.failed || f.missing || f.overflows || f.clockErrors) {
                    std::cerr << f.message.toStdString() << " gaps " << f.missing << " overruns "
                              << f.overflows << " clocks " << f.clockErrors << '\n';
                    return 1;
                }
                auto& r = f.analysis;
                if (!r.channelValid || !std::isfinite(r.channelDb) || r.vbwHz != 30 ||
                    r.density.size() != sa::columns * sa::levels ||
                    !(*std::max_element(r.density.begin(), r.density.end()) > 0))
                    return 2;
                if (!trigger && f.elapsed >= (options.simulation ? .5 : 10.)) {
                    double rate = f.processed / f.elapsed;
                    std::cout << f.elapsed << " s, " << rate / 1e6 << " MS/s, " << r.windows / f.elapsed
                              << " FFT/s, " << r.windows << " FFTs, 0 drops, channel " << r.channelDb
                              << " dBFS\n";
                    auto expected = options.simulation ? 2 * f.processed / options.size - 1
                                                       : f.processed / f.settings.size;
                    if (r.windows != expected || (!options.simulation && rate < .99 * options.rate))
                        return 3;
                    complete = true;
                    break;
                }
                if (trigger && f.done && r.event) {
                    if (r.event->size() != (options.simulation ? 84096 : 88192) || r.hitSample < 40000 ||
                        std::abs(r.hitOffsetHz - a.offsetHz) > a.widthHz / 2 || r.hitDb < a.thresholdDb)
                        return 4;
                    std::cout << "Trigger at sample " << r.hitSample << ", " << r.hitOffsetHz << " Hz, "
                              << r.hitDb << " dBFS, " << r.event->size() << " IQ\n";
                    complete = true;
                    break;
                }
            }
            if (!complete)
                return 5;
        }
    }
    // Reconstruct the frozen trace independently from the recorded trigger window.
    const int n = f.settings.size;
    FFT fft(n);
    Trace trace(n);
    for (int k = 0; k < (options.simulation ? 1 : f.settings.view.radio.groups()); ++k)
        fft.accumulate(std::span(*f.analysis.event).subspan(40000 + k * n, n), trace);
    FFT::decibels(trace);
    double error = 0;
    for (int i = 0; i < n; ++i) {
        double delta = std::abs(trace[i] - f.db[i]);
        if (options.simulation && delta > .001)
            return 6;
        error += delta;
    }
    std::cout << "Trigger MAE " << error / n << " dB" << std::endl;
    if (!(error / n < .5))
        return 6;
}
