#pragma once
#include "dsp/analyzer.h"
#include "dsp/demod.h"
#include "recorder.h"
#include "plan.h"
#include <QString>
#include <QObject>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

struct Settings
{
    bool simulation = false, sweep = false, running = true;
    double span = 0;
    sa::Plan view;
    bool usbTest = false, repeatSweep = false;
    audio::Mode audioMode = audio::Mode::Off;
    int audioWidth = 0;
    double center = 2437e6, rate = 8e6, gain = 28, targetRbw = 0;
    int channel = 0, size = 4096;
    int bits = 16, frameBytes = 0;
    QString capture;
    sa::Options analysis;
};

struct Frame
{
    Settings settings;
    Trace db;
    sa::Result analysis;
    double low = 0, high = 0, samplesPerSec = 0, fftPerSec = 0;
    int audioDrops = 0;
    bool voiceSync = false;
    double voiceDb = -160;
    int overflows = 0, progress = 0, steps = 0;
    long long pass = 0;
    long long missing = 0;
    double elapsed = 0;
    double edgeBoostDb = 0;
    long long processed = 0;
    int clockErrors = 0;
    QString message;
    bool failed = false, done = false;
};

class Worker : public QObject
{
    Q_OBJECT
public:
    Worker();
    ~Worker();
    void apply(Settings settings);
    bool take(Frame& out);
    bool waitIdle();
    std::atomic<int> volume{10}, squelchDb{-65};
    std::atomic<bool> speech = false, squelch = false;
    Recorder recorder;
signals:
    void frameReady();

private:
    std::mutex mutex;
    std::condition_variable idle;
    unsigned released = 0;
    Settings request;
    Frame latest;
    bool ready = false;
    std::atomic<unsigned> revision{0};
    std::jthread thread;
    void run(std::stop_token stop);
    void measure(vrf::Receiver& device, Frame& frame, unsigned version, std::stop_token stop);
    void publish(unsigned version, const Frame& frame);
};
