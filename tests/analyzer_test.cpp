#include "dsp/analyzer.h"
#include <algorithm>
#include <iostream>
#include <numbers>
#include <stdexcept>
using namespace sa;

constexpr int n = 1024;

void check(bool ok, const char* message)
{
    if (!ok)
        throw std::runtime_error(message);
}

std::vector<IQ> tone(float level, int k = 0)
{
    std::vector<IQ> x(n);
    for (int i = 0; i < n; ++i)
        x[i] = std::polar(level, float(2 * std::numbers::pi * k * i / n));
    return x;
}

int main()
{
    Trace db;
    Result r;
    for (int w = 0; w < 7; ++w)
    {
        Options o;
        o.window = Window(w);
        FFT fft(n, o.window);
        o.widthHz = 1.024e6;
        Analyzer a(fft, n, 1.024e6, o);
        a.push(tone(.5f, -512));
        a.read(db, r);
        check(std::abs(db.front() + 6.0206) < .002, "tone scaling");
        check(r.channelValid && std::abs(r.channelDb + 6.0206) < .002, "integrated power");
        check(r.rbwHz >= 999 && r.rbwHz <= 3800, "bandwidth");
    }
    check(FFT::autoSize(8e6, Window::Hann, 3000) == 4096, "auto size");
    FFT fft(n, Window::Rectangle);
    for (int d = 0; d < 4; ++d)
    {
        Options o;
        o.detector = Detector(d);
        o.widthHz = 1000;
        Analyzer a(fft, n, 1.024e6, o);
        a.push(tone(.25f));
        a.push(tone(1.f));
        a.push(tone(.5f));
        a.read(db, r);
        double expected[] = {1, .0625, .4375, .25};
        check(std::abs(db[n / 2] - 10 * std::log10(expected[d])) < .001, "detector");
        check(std::abs(r.channelDb - 10 * std::log10(.4375)) < .001, "channel vs detector");
    }
    for (int m = 0; m < 4; ++m)
    {
        Options o;
        o.mode = Mode(m);
        Analyzer a(fft, n, 1.024e6, o);
        for (auto v : {1.f, .25f, .5f})
        {
            a.push(tone(v));
            a.read(db, r);
        }
        double expected[] = {.25, 1, .0625, .4375};
        check(std::abs(db[n / 2] - 10 * std::log10(expected[m])) < .001, "trace");
    }
    Options o;
    o.widthHz = 2e3;
    o.offsetHz = 250;
    o.vbwHz = 250;
    Analyzer a(fft, n, 1.024e6, o);
    a.push(tone(0));
    a.read(db, r);
    a.push(tone(1, 1));
    a.read(db, r);
    check(std::abs(r.channelDb - 10 * std::log10(.75)) < .001, "fractional bin");
    check(std::abs(db[n / 2 + 1] - 10 * std::log10(std::sqrt(3.) - 1)) < .001, "one pole");
    o.overlap = true;
    o.persistence = true;
    o.trigger = true;
    o.offsetHz = 128000;
    o.widthHz = 16000;
    o.thresholdDb = -9;
    o.preMs = 2;
    o.postMs = 2;
    Analyzer burst(fft, n, 1.024e6, o);
    std::vector<IQ> all;
    for (int i = 0; i < 7; ++i)
    {
        auto x = i == 3 ? tone(1, 128) : tone(.1f * (i + 1), 0);
        all.insert(all.end(), x.begin(), x.end());
        bool done = burst.push(x);
        check(done == (i >= 5), "trigger length");
        if (done)
            break;
    }
    Result b;
    burst.read(db, b);
    check(b.hitSample == 2560 && b.hitOffsetHz == 128000, "half-hop trigger");
    check(b.event && b.event->size() == 5 * n, "IQ length");
    check(std::equal(b.event->begin(), b.event->end(), all.begin() + 512), "IQ continuity");
    check(b.windows == 6 && b.density.size() == columns * levels, "overlap");
    check(*std::max_element(b.density.begin(), b.density.end()) > 0, "density");
    burst.reset();
    check(!burst.push(tone(1, 128)) && burst.count() == 1, "reset and prefill");
    o.widthHz = 2e6;
    bool rejected = false;
    try
    {
        Analyzer invalid(fft, n, 1.024e6, o);
    }
    catch (std::invalid_argument&)
    {
        rejected = true;
    }
    check(rejected, "invalid mask");
    std::cout << "Analyzer checks passed\n";
}
