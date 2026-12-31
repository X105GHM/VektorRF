#include "worker.h"
#include "device/fpga.h"
#include "device/speaker.h"
#include <QSaveFile>
#include <algorithm>
#include <chrono>
#include <stdexcept>

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

void Worker::measure(vrf::Receiver& device, Frame& frame, unsigned version, std::stop_token stop)
{
    auto active = [&]
    {
        return !stop.stop_requested() && version == revision;
    };
    auto& s = frame.settings;
    const auto& view = s.view;
    auto c = view.radio;
    c.gain = s.gain;
    auto& a = s.analysis;
    const int width = view.points;
    const double bw = c.bandwidth();
    frame.low = s.center - view.actualSpan() / 2;
    frame.high = s.center + view.actualSpan() / 2;
    frame.steps = view.steps;
    frame.analysis.rbwHz = view.spacing() * (c.rectangular ? 1 : 1.5);
    auto start = Clock::now(), last = start;
    if (view.steps > 1)
    {
        frame.db.assign(width, NAN);
        do
        {
            ++frame.pass;
            const auto passStart = Clock::now();
            for (int i = 0; i < view.steps && active(); i++)
            {
                c.center = view.tune(i);
                device.stream(
                    c, active,
                    [&](const vrf::Spectrum& packet, std::span<const IQ>)
                    {
                        auto bins = packet.power.begin() + view.source(i);
                        std::transform(bins, bins + view.length(i), frame.db.begin() + view.first(i),
                            [](float p)
                            {
                                return 10.f * std::log10(std::max(1e-16f, p));
                            });
                        return false;
                    },
                    true);
                if (!active())
                    return;
                frame.progress = i + 1;
                const bool complete = frame.progress == view.steps;
                frame.done = complete && !s.repeatSweep;
                auto now = Clock::now();
                frame.elapsed = std::chrono::duration<double>(now - start).count();
                // Only the first pass may show an incomplete trace. Later
                // passes replace the entire trace atomically.
                if (complete || (frame.pass == 1 && now - last >= 100ms))
                {
                    frame.message = QString("Sweep %1    ·    %2 / %3    ·    %4 s    ·    %5 Messpunkte")
                                        .arg(frame.pass)
                                        .arg(frame.progress)
                                        .arg(frame.steps)
                                        .arg(std::chrono::duration<double>(now - passStart).count(), 0, 'f', 2)
                                        .arg(width);
                    publish(version, frame);
                    last = now;
                }
            }
        } while (s.repeatSweep && active());
        return;
    }
    a.displayBins = width;
    auto gains = view.edgeGains();
    if (!gains.empty())
        frame.edgeBoostDb = 10 * std::log10(gains[view.source(0)]);
    sa::Analyzer analyzer(vrf::bins, bw, a, c.groups(), c.decimate ? 2 : 1, std::move(gains));
    std::unique_ptr<audio::Demod> demod;
    std::unique_ptr<audio::Speaker> speaker;
    std::vector<float> pcm;
    if (s.audioMode != audio::Mode::Off)
    {
        demod = std::make_unique<audio::Demod>(s.audioMode, c.rate, s.audioWidth);
        speaker = std::make_unique<audio::Speaker>();
    }
    std::vector<IQ> recording;
    const size_t total = size_t(std::llround(c.rate / 4));
    if (!s.capture.isEmpty())
        recording.reserve(total);
    auto stats = start;
    long long samples = 0;
    device.stream(c, active,
        [&](const vrf::Spectrum& packet, std::span<const IQ> iq)
        {
            auto now = Clock::now();
            if (!frame.processed)
                start = last = stats = now;
            if (c.withIq)
                recorder.push(iq, packet.ticks / c.clock);
            const int group = c.groups() * int(vrf::bins) * (c.decimate ? 2 : 1);
            if (frame.processed)
                samples += group;
            frame.processed += group;
            if (demod)
            {
                demod->filters(speech, squelch, squelchDb);
                demod->push(iq, pcm);
                speaker->write(pcm, volume.load());
                frame.audioDrops = speaker->drops();
                frame.voiceSync = demod->synced();
                frame.voiceDb = demod->levelDb();
            }
            if (!s.capture.isEmpty())
            {
                size_t take = std::min(total - recording.size(), iq.size());
                recording.insert(recording.end(), iq.begin(), iq.begin() + take);
                if (recording.size() == total)
                {
                    QSaveFile file(s.capture);
                    qint64 bytes = qint64(total * sizeof(IQ));
                    if (!file.open(QIODevice::WriteOnly) || file.write(reinterpret_cast<const char*>(recording.data()), bytes) != bytes ||
                        !file.commit())
                        throw std::runtime_error(file.errorString().toStdString());
                    frame.message = "IQ gespeichert  ·  " + s.capture;
                    frame.done = true;
                }
            }
            if (analyzer.pushPower(packet.power, iq))
                frame.done = true;
            if (analyzer.collecting() && !frame.done)
                return true;
            frame.elapsed = std::chrono::duration<double>(now - start).count();
            if (now - stats >= 500ms || frame.done)
            {
                double elapsed = std::chrono::duration<double>(now - stats).count();
                frame.samplesPerSec = elapsed > 0 ? samples / elapsed : 0;
                frame.fftPerSec = frame.samplesPerSec / c.rate * bw / vrf::bins;
                samples = 0;
                stats = now;
            }
            if (now - last >= 33ms || frame.done || frame.processed == group)
            {
                analyzer.read(frame.db, frame.analysis);
                if (width < int(vrf::bins))
                {
                    auto src = frame.db.begin() + view.source(0);
                    std::move(src, src + width, frame.db.begin());
                    frame.db.resize(width);
                }
                publish(version, frame);
                last = now;
            }
            return !frame.done && active();
        });
}
