#pragma once
#include "fft.h"
#include "gpu.h"
#include <cstdint>
#include <memory>

namespace sa
{
    enum class Detector
    {
        Peak,
        Negative,
        RMS,
        Sample
    };
    enum class Mode
    {
        Write,
        Max,
        Min,
        Average
    };

    struct Options
    {
        Window window = Window::Hann;
        Detector detector = Detector::Peak;
        Mode mode = Mode::Write;
        bool overlap = false, persistence = false, trigger = false;
        bool gpu = false;
        int displayBins = 0;
        double vbwHz = 0, offsetHz = 0, widthHz = 1e6;
        double thresholdDb = -25;
        int preMs = 5, postMs = 5;
    };

    inline constexpr int columns = 512, levels = 160;

    struct Result
    {
        Trace density;
        double rbwHz = 0, vbwHz = 0, channelDb = -160;
        bool channelValid = false;
        long long windows = 0;
        double hitDb = -160, hitOffsetHz = 0;
        long long hitSample = -1;
        std::shared_ptr<const std::vector<IQ>> event;
    };

    // Frames are display intervals. Filtering, mask tests and density use every FFT.
    class Analyzer
    {
    public:
        Analyzer(FFT& fft, int size, double rate, const Options& options);
        Analyzer(int size, double rate, const Options& options, int groupSize, int divisor, Trace gains = {});
        bool pushPower(std::span<const float> linear, std::span<const IQ> iq = {});
        bool push(std::span<const IQ> block);
        void read(Trace& db, Result& result);
        void reset();

        int hop() const
        {
            return stride;
        }

        long long count() const
        {
            return windows;
        }

        bool collecting() const
        {
            return bool(capture);
        }

    private:
        std::unique_ptr<GpuFft> gpu;
        std::vector<IQ> joined;
        Analyzer(FFT* fft, int size, double rate, const Options& options, int hop, int divisor);
        FFT* fft;
        const Options opt;
        const int n, stride;
        const double fs, step, enbw;
        const int divisor;
        double alpha = 1, vbw = 0, threshold = 0, channel = 0;
        int first = 0, end = 0, maskFirst = 0, maskEnd = 0;
        Trace weights, power, video, detected, history, hits, density, powerGains;
        long long windows = 0, frames = 0, interval = 0;
        std::vector<IQ> tail, ring;
        size_t cursor = 0, stored = 0, post = 0;
        std::shared_ptr<std::vector<IQ>> capture;
        Result hit;
        bool process(std::span<const IQ> input, std::span<const float> bins = {});
        void remember(std::span<const IQ> fresh);
        bool finish(std::span<const IQ> fresh);
    };
} // namespace sa
