#pragma once
#include "dsp/fft.h"
#include <QString>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <deque>
struct Settings;

// A bounded queue isolates disk stalls from UHD reads. On loss we close the
// recording at the first uncertain block and keep the valid prefix.
class Recorder
{
    std::mutex mutex;
    std::condition_variable changed;
    std::deque<std::vector<IQ>> queue;
    std::atomic<bool> active = false;
    std::atomic<qint64> written = 0;
    QString error;
    double startTime = -1;
    std::thread writer;
    void save(QString path, Settings config);

public:
    ~Recorder();
    void begin(QString path, const Settings& config);
    void push(std::span<const IQ> iq, double timestamp);
    void fail(QString reason);

    bool running() const
    {
        return active.load();
    }

    qint64 samples() const
    {
        return written.load();
    }

    QString finish();
};
