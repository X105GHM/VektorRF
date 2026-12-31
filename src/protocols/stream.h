#pragma once
#include "dsss.h"
#include <mutex>
#include <thread>

namespace protocol
{
    struct Snapshot
    {
        Frames frames;
        std::vector<IQ> constellation;
        Trace spectrum;
        quint64 samples = 0, gaps = 0, dropped = 0, headers = 0, busy = 0, windows = 0;
        bool done = false;
        QString error;
    };

    class Stream
    {
    public:
        Stream(int channel, int gain, QString iqPath = {});
        Snapshot poll();

    private:
        void run(std::stop_token stop, int channel, int gain, const QString& path);
        std::mutex mutex;
        Snapshot data;
        std::jthread worker;
    };
} // namespace protocol
