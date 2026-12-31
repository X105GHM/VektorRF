#include "worker.h"
#include "device/radio.h"
#include "device/speaker.h"
#include "device/reference.h"
#include <QSaveFile>
#include <algorithm>
#include <chrono>
#include <memory>
#include <numbers>
#ifdef VECTORRF_TEST
    #include "../tests/iq_fixture.h"
#endif

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

#ifdef VECTORRF_TEST
    namespace
    {
        void save(const QString& path, const std::vector<IQ>& data)
        {
            QSaveFile file(path);
            auto bytes = qint64(data.size() * sizeof(IQ));
            if (!file.open(QIODevice::WriteOnly) || file.write(reinterpret_cast<const char*>(data.data()), bytes) != bytes || !file.commit())
                throw std::runtime_error(file.errorString().toStdString());
        }
    } // namespace

#endif
Worker::Worker()
    : thread(
          [this](std::stop_token stop)
          {
              run(stop);
          })
{
}

Worker::~Worker()
{
    thread.request_stop();
    thread.join();
}

void Worker::apply(Settings s)
{
    std::lock_guard lock(mutex);
    request = s;
    ready = false;
    ++revision;
}

bool Worker::waitIdle()
{
    std::unique_lock lock(mutex);
    return idle.wait_for(lock, 3s,
        [&]
        {
            return released == revision.load();
        });
}

void Worker::publish(unsigned v, const Frame& frame)
{
    bool notify;
    {
        std::lock_guard lock(mutex);
        // A retune can finish while the previous frame is still in flight.
        if (v != revision)
            return;
        notify = !ready;
        latest = frame;
        ready = true;
    }
    // A slow GUI has at most one outstanding notification. The analyzer
    // continues processing all incoming packets independently of rendering.
    if (notify)
        emit frameReady();
}

bool Worker::take(Frame& out)
{
    std::lock_guard lock(mutex);
    if (!ready)
        return false;
    std::swap(out, latest);
    ready = false;
    return true;
}

void Worker::run(std::stop_token stop)
{
    std::unique_ptr<Radio, decltype(&radio_close)> radio(nullptr, radio_close);
    std::unique_ptr<vrf::Receiver> fpga;
    unsigned version = 0;
    int frameBytes = 0;
    while (!stop.stop_requested())
    {
        if (version == revision)
        {
            std::this_thread::sleep_for(10ms);
            continue;
        }
        Frame frame;
        auto& s = frame.settings;
        {
            std::lock_guard lock(mutex);
            version = revision;
            s = request;
        }
        auto active = [&]
        {
            return !stop.stop_requested() && version == revision;
        };
        auto check = [&](int rc)
        {
            if (rc < 0)
                throw std::runtime_error(radio_error(radio.get()));
        };
        try
        {
            radio_stop(radio.get());
            if (!s.running || s.simulation || frameBytes != s.frameBytes)
                radio.reset();
            if (!s.running || s.simulation || s.usbTest)
                fpga.reset();
            if (!s.running)
            {
                std::lock_guard lock(mutex);
                released = version;
                idle.notify_all();
                continue;
            }
            if (!s.simulation && !s.usbTest)
            {
                radio.reset();
                if (s.channel)
                    throw std::invalid_argument("Spektrummessung benötigt RX0");
                if (!s.view.points)
                {
                    double span = s.span > 0 ? s.span : (s.sweep ? 5930e6 : s.rate);
                    if (s.sweep && !s.span)
                        s.center = 3035e6;
                    s.view = sa::plan(s.center, span, 0, s.targetRbw, s.analysis.window == Window::Rectangle, false,
                        s.analysis.trigger || s.audioMode != audio::Mode::Off || !s.capture.isEmpty(), 0,
                        s.audioMode != audio::Mode::Off ? 384000. : 0.);
                }
                s.size = vrf::bins;
                s.rate = s.view.radio.rate;
                s.bits = 16;
                s.sweep = s.view.steps > 1;
                if (!fpga)
                    fpga = std::make_unique<vrf::Receiver>();
                if (!s.view.radio.loHz)
                    s.view.reuseClock(fpga->clock());
                measure(*fpga, frame, version, stop);
                continue;
            }
            if (s.usbTest)
            {
                requireImages();
                if (!radio)
                {
                    char error[512] = {};
                    frameBytes = s.frameBytes;
                    radio.reset(radio_open(boardSerial(), frameBytes, error));
                    if (!radio)
                        throw std::runtime_error(error);
                }
                double requested = s.rate;
                check(radio_configure(radio.get(), s.channel, &s.rate, &s.gain, s.bits));
                if (std::abs(s.rate - requested) > 1)
                    throw std::runtime_error("IQ-Rate nicht übernommen");
                check(radio_tune(radio.get(), &s.center));
                std::vector<IQ> iq(16384);
                check(radio_start(radio.get(), 0));
                double next = -1;
                auto start = Clock::now(), last = start;
                while (active())
                {
                    double stamp = 0;
                    int n = radio_read(radio.get(), iq.data(), iq.size(), &stamp);
                    check(n);
                    if (!n)
                        ++frame.overflows;
                    else
                    {
                        long long gap = next < 0 ? 0 : std::llround((stamp - next) * s.rate);
                        if (gap < 0)
                            ++frame.clockErrors;
                        else
                            frame.missing += gap;
                        frame.processed += n;
                        next = stamp + n / s.rate;
                    }
                    auto now = Clock::now();
                    if (now - last >= 50ms || !n || frame.missing || frame.clockErrors)
                    {
                        frame.elapsed = std::chrono::duration<double>(now - start).count();
                        publish(version, frame);
                        last = now;
                        if (!n || frame.missing || frame.clockErrors)
                            break;
                    }
                }
                continue;
            }
            #ifdef VECTORRF_TEST
                if (s.sweep || !s.capture.isEmpty())
                    s.analysis.trigger = false;
                if (!std::isfinite(s.span) || s.span < 0 || s.span > 5930e6 || (!s.sweep && s.span > s.rate + 1))
                    throw std::invalid_argument("Ungültige Span-Einstellung");
                double span = s.span > 0 ? s.span : (s.sweep ? 5930e6 : s.rate);
                double center = s.sweep && !s.span ? 3035e6 : s.center;
                if (s.sweep && (center - span / 2 < 70e6 || center + span / 2 > 6e9))
                    throw std::invalid_argument("Sweep außerhalb 70 MHz – 6 GHz");
                int bins = s.size;
                if (!s.sweep)
                {
                    bins = 2 * std::clamp(int(std::round(span * s.size / (2 * s.rate))), 1, s.size / 2);
                    span = bins * s.rate / s.size;
                    s.analysis.displayBins = bins;
                }
                if (s.sweep || s.size > 4096)
                    s.analysis.gpu = false;
                FFT fft(s.size, s.analysis.window);
                sa::Analyzer analyzer(fft, s.size, s.rate, s.analysis);
                frame.analysis.rbwHz = fft.enbw() * s.rate / s.size;
                frame.low = center - span / 2;
                frame.high = center + span / 2;
                Sweep sweep(frame.low, frame.high, s.rate);
                frame.steps = s.sweep ? sweep.steps : 0;
                int sweepBins = int(std::clamp(std::floor(span / s.rate * s.size * .98), 2., 4096.));
                frame.db.resize(s.sweep ? sweepBins : bins, NAN);
                std::unique_ptr<audio::Demod> demod;
                std::unique_ptr<audio::Speaker> speaker;
                std::vector<float> pcm;
                if (s.audioMode != audio::Mode::Off && !s.sweep && !s.analysis.trigger && s.capture.isEmpty())
                {
                    demod = std::make_unique<audio::Demod>(s.audioMode, s.rate);
                    speaker = std::make_unique<audio::Speaker>();
                    pcm.reserve(1024);
                }
                Trace power(s.size);
                std::vector<IQ> iq(s.sweep ? 2 * s.size : std::max(s.size, s.analysis.gpu ? 32768 : 16384));
                std::vector<IQ> recording;
                if (!s.capture.isEmpty())
                    recording.reserve(size_t(s.rate / 4));
                #ifdef VECTORRF_TEST
                    std::mt19937 rng(44);
                #endif
                if (radio && !s.sweep)
                    check(radio_start(radio.get(), 0));

                auto start = Clock::now(), last = start, stats = start;
                long long samples = 0, transforms = 0;
                double expected = -1;
                while (active())
                {
                    double hz = s.sweep ? sweep.center(frame.progress) : s.center;
                    if (radio)
                    {
                        if (s.sweep)
                        {
                            check(radio_tune(radio.get(), &hz));
                            check(radio_start(radio.get(), iq.size()));
                        }
                        size_t filled = 0;
                        const auto blockStart = Clock::now();
                        while (filled < iq.size() && active())
                        {
                            if (Clock::now() - blockStart > 2s)
                                throw std::runtime_error("Kein vollständiger IQ-Block. Abtastrate senken oder Verbindung prüfen.");
                            double timestamp;
                            int n = radio_read(radio.get(), iq.data() + filled, iq.size() - filled, &timestamp);
                            check(n);
                            if (!n)
                            {
                                if (s.sweep || !s.capture.isEmpty() || s.analysis.trigger)
                                    throw std::runtime_error("RX-Überlauf bei Einzelmessung");
                                recorder.fail("RX-Überlauf");
                                ++frame.overflows;
                                analyzer.reset();
                                if (demod)
                                    demod->reset();
                                filled = 0;
                                continue;
                            }
                            if (!s.sweep && expected >= 0)
                            {
                                auto gap = std::llround((timestamp - expected) * s.rate);
                                if (gap != 0)
                                {
                                    recorder.fail("IQ-Zeitlücke");
                                    if (gap > 0)
                                        frame.missing += gap;
                                    else
                                        ++frame.clockErrors;
                                    if (!s.capture.isEmpty() || s.analysis.trigger)
                                        throw std::runtime_error("IQ-Datenlücke");
                                    analyzer.reset();
                                    if (demod)
                                        demod->reset();
                                    if (filled)
                                        std::move(iq.begin() + filled, iq.begin() + filled + n, iq.begin());
                                    filled = 0;
                                }
                            }
                            expected = timestamp + n / s.rate;
                            filled += n;
                        }
                        if (!active())
                            break;
                    }
                    else
                    {
                        #ifdef VECTORRF_TEST
                            generate(iq, s, hz, rng, frame.processed);
                            if (!s.sweep)
                                std::this_thread::sleep_for(8ms);
                        #else
                            throw std::runtime_error("Kein Empfangsger?t");
                        #endif
                    }
                    if (!s.sweep)
                        recorder.push(iq, radio ? expected - iq.size() / s.rate : frame.processed / s.rate);
                    samples += iq.size();
                    frame.processed += iq.size();
                    if (!s.capture.isEmpty())
                    {
                        auto take = std::min(iq.size(), size_t(s.rate / 4) - recording.size());
                        recording.insert(recording.end(), iq.begin(), iq.begin() + take);
                        if (recording.size() == size_t(s.rate / 4))
                        {
                            radio_stop(radio.get());
                            save(s.capture, recording);
                            frame.message = "IQ gespeichert  ·  " + s.capture;
                            frame.done = true;
                        }
                    }
                    if (s.sweep)
                    {
                        fft.measure(std::span(iq).subspan(s.size), power);
                        ++transforms;
                        FFT::decibels(power);
                        sweep.merge(frame.db, hz, power);
                        frame.done = ++frame.progress == frame.steps;
                    }
                    else
                    {
                        if (demod)
                        {
                            demod->filters(speech, squelch, squelchDb);
                            demod->push(iq, pcm);
                            speaker->write(pcm, volume.load());
                            frame.audioDrops = speaker->drops();
                        }
                        auto before = analyzer.count();
                        if (analyzer.push(iq))
                        {
                            radio_stop(radio.get());
                            frame.done = true;
                        }
                        transforms += analyzer.count() - before;
                        if (analyzer.collecting() && !frame.done)
                            continue;
                    }
                    auto now = Clock::now();
                    frame.elapsed = std::chrono::duration<double>(now - start).count();
                    if (now - stats >= 500ms || frame.done)
                    {
                        double dt = std::chrono::duration<double>(now - stats).count();
                        frame.samplesPerSec = samples / dt;
                        frame.fftPerSec = transforms / dt;
                        samples = transforms = 0;
                        stats = now;
                    }
                    if (now - last >= 33ms || frame.done)
                    {
                        if (!s.sweep)
                        {
                            analyzer.read(frame.db, frame.analysis);
                            if (int(frame.db.size()) > bins)
                            {
                                auto first = frame.db.begin() + (s.size - bins) / 2;
                                std::move(first, first + bins, frame.db.begin());
                                frame.db.resize(bins);
                            }
                        }
                        else if (frame.done)
                        {
                            frame.message =
                                QString("Sweep abgeschlossen  ·  %1 s").arg(std::chrono::duration<double>(now - start).count(), 0, 'f', 2);
                        }
                        publish(version, frame);
                        last = now;
                    }
                    if (frame.done)
                        break;
                }
            #endif
        }
        catch (const std::exception& e)
        {
            fpga.reset();
            recorder.fail(QString::fromUtf8(e.what()));
            radio.reset();
            frame.db.clear();
            frame.failed = true;
            frame.message = QString::fromUtf8(e.what());
            publish(version, frame);
        }
    }
}
