#include "spectrum/plan.h"
#include "dsp/analyzer.h"
#include <iostream>
#include <stdexcept>
#include <cmath>

static void check(bool valid)
{
    if (!valid)
        throw std::runtime_error("Span regression");
}

int main()
{
    for (double span : {100., 1000., 5000., 10000., 15500., 50000., 123456., 200000., 500000., 1e6, 2e6, 8e6, 10e6, 16e6, 20e6, 31.8e6,
             32e6, 33e6, 40e6, 40.1e6, 80e6, 150e6, 5930e6})
        for (int points : {0, 2048, 4096, 8192, 16384})
        {
            auto p = sa::plan(3035e6, span, points, 0, false, false, false);
            auto& c = p.radio;
            check(vrf::supported(c.rate, c.clock));
            check(std::abs(p.actualSpan() - span) <= p.spacing() + .001);
            if (!points && span >= 5000 && span <= 40e6)
                check(p.steps == 1 && p.points == 1024 && std::abs(span - c.bandwidth()) < .01);
            int next = 0;
            for (int i = 0; i < p.steps; i++)
            {
                check(p.first(i) == next && p.source(i) >= 0 && p.source(i) + p.length(i) <= 1024);
                if (p.steps > 1)
                    check(p.source(i) >= 520 || p.source(i) + p.length(i) <= 504);
                check(p.tune(i) >= 70e6 && p.tune(i) <= 6e9);
                double first = p.tune(i) + (p.source(i) - 512) * p.spacing();
                double nominal = 3035e6 - p.actualSpan() / 2 + (next + (p.steps > 1 ? .5 : 0)) * p.spacing();
                check(std::abs(first - nominal) < .001);
                next += p.length(i);
            }
            check(next == p.points);
        }
    for (double width : {17.5e6, 8.75e6, 4.375e6, 2.1875e6, 1.09375e6, 546875.})
    {
        auto zoom = sa::plan(338e6 + 4.5e6 * width / 35e6, width, 0, 0, false, false, false);
        zoom.reuseClock(35e6);
        zoom.anchorLO(342.5e6);
        check(zoom.radio.loHz == 342.5e6 && zoom.radio.clock == 35e6 && zoom.points == 1024);
    }
    auto outside = sa::plan(360e6, 17.5e6, 0, 0, false, false, false);
    outside.anchorLO(342.5e6);
    check(!outside.radio.loHz);
    auto edgeZoom = sa::plan(333.75e6, 17.5e6, 0, 0, false, false, false);
    edgeZoom.anchorLO(342.5e6);
    check(!edgeZoom.radio.loHz);
    for (double span : {1e3, 5e3, 62500., 2e6, 10e6, 17.5e6, 35e6, 40e6, 80e6, 5930e6})
    {
        auto base = sa::plan(3035e6, span, 0, 0, false, false, false);
        auto off = sa::plan(3035e6, span, 0, 0, false, false, false, 0, 0, sa::Flatness::Off);
        auto guard = sa::plan(3035e6, span, 0, 0, false, false, false, 0, 0, sa::Flatness::Guard);
        check(off.edgeGains().empty() && guard.edgeGains().empty());
        check(base.points == guard.points && base.spacing() == guard.spacing());
        check(base.points == off.points && base.spacing() == off.spacing());
        check(guard.guardBins() >= 112);
        for (int i = 0; i < guard.steps; i++)
        {
            check(guard.source(i) >= 112 && guard.source(i) + guard.length(i) <= 912);
            auto first = guard.tune(i) + (guard.source(i) - 512) * guard.spacing();
            auto expected = 3035e6 - guard.actualSpan() / 2 + (guard.first(i) + (guard.steps > 1 ? .5 : 0)) * guard.spacing();
            check(std::abs(first - expected) < .001);
        }
        auto g = base.edgeGains();
        if (base.steps > 1 || base.points <= 800)
        {
            check(g.empty());
            continue;
        }
        check(g.size() == 1024 && g[0] > 1.9f && g[0] < 2.82f && g[112] == 1.f && g[512] == 1.f);
        for (int i = 1; i <= 512; i++)
            check(g[i] == g[1024 - i] && g[i] <= g[i - 1] && g[i] >= 1.f);
    }
    auto oversampled = sa::plan(342.5e6, 16e6, 0, 0, false, false, false);
    oversampled.reuseClock(16e6);
    check(oversampled.radio.clock == 32e6 && oversampled.radio.rate == 16e6 && oversampled.points == 1024);
    auto wide = sa::plan(2400e6, 40e6, 0, 0, false, false, false);
    check(wide.steps == 1 && wide.radio.clock == 40e6 && wide.spacing() == 39062.5);
    auto scan = sa::plan(2400e6, 80e6, 0, 0, false, false, false);
    check(scan.steps > 1 && scan.radio.clock == wide.radio.clock && scan.points == 4096);
    auto narrow = sa::plan(2400e6, 10e6, 0, 0, false, false, false);
    narrow.reuseClock(40e6);
    check(narrow.radio.clock == 40e6 && narrow.points == 1024);
    narrow.reuseClock(32e6);
    check(narrow.radio.clock == 40e6);
    auto detail = sa::plan(100e6, 10e6, 0, 1000, false, false, false);
    check(detail.spacing() * 1.5 <= 1000.01 && detail.steps > 1);
    auto rec = sa::plan(100e6, 1e6, 0, 0, false, false, true, 2e6);
    check(rec.radio.rate == 2e6 && rec.radio.decimate && rec.radio.withIq && !rec.radio.longPeak);
    try
    {
        sa::plan(100e6, 20e6, 0, 0, false, false, true);
        return 1;
    }
    catch (const std::invalid_argument&)
    {
    }
    sa::Options a;
    a.trigger = true;
    a.preMs = 1;
    a.postMs = 1;
    a.widthHz = 50000;
    sa::Analyzer analyzer(1024, 1e6, a, 8, 2);
    Trace db, linear(1024, 1e-9f);
    std::vector<IQ> iq(16384);
    for (int k = 0; k < 4; k++)
    {
        linear[512] = k == 2 ? .1f : 1e-9f;
        for (int i = 0; i < int(iq.size()); i++)
            iq[i] = {float(k * 16384 + i), 0};
        check(analyzer.pushPower(linear, iq) == (k == 3));
    }
    sa::Result result;
    analyzer.read(db, result);
    check(std::abs(result.hitDb + 10) < 1e-5 && std::abs(db[512] + 10) < 1e-5);
    check(result.event && result.event->size() == 20384 && result.hitSample == 32768);
    for (int i = 0; i < int(result.event->size()); i++)
        check((*result.event)[i].real() == float(30768 + i));
    // Inject a known edge tone and an unmodified central tone in the same packet.
    auto gains = wide.edgeGains();
    sa::Options mask;
    mask.window = Window::Rectangle;
    mask.offsetHz = -500e3;
    mask.widthHz = 1000;
    mask.trigger = true;
    mask.thresholdDb = -19.;
    mask.preMs = 0;
    mask.postMs = 0;
    sa::Analyzer corrected(1024, 1024e3, mask, 8, 1, gains);
    Trace packet(1024, 0.f);
    packet[12] = .01f;
    packet[512] = .1f;
    check(corrected.pushPower(packet, std::span(iq).first(8192)));
    corrected.read(db, result);
    check(std::abs(db[512] + 10) < 1e-5 && std::abs(db[12] + 20 - 3.29) < 1e-4);
    check(std::abs(result.hitDb - db[12]) < 1e-4 && result.hitOffsetHz == -500e3);
    check(std::abs(result.channelDb - db[12]) < 1e-4 && packet[12] == .01f);
    check(result.event && result.event->size() == 8192 && result.event->front() == iq.front());
    std::cout << "Span, sweep grid and grouped IQ trigger verified\n";
}
