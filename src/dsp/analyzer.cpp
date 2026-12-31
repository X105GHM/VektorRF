#include "analyzer.h"
#include <algorithm>
#include <functional>
#include <numbers>
#include <stdexcept>

namespace sa
{
    namespace
    {
        double dbfs(double x)
        {
            return 10 * std::log10(std::max(1e-16, x));
        }
    } // namespace

    Analyzer::Analyzer(FFT& transform, int size, double rate, const Options& options)
        : Analyzer(&transform, size, rate, options, options.overlap ? size / 2 : size, 1)
    {
    }

    Analyzer::Analyzer(int size, double rate, const Options& options, int groupSize, int div, Trace gains)
        : Analyzer(nullptr, size, rate, options, size * groupSize, div)
    {
        if (!gains.empty() && (gains.size() != size_t(size) || !std::ranges::all_of(gains,
                                                                   [](float g)
                                                                   {
                                                                       return std::isfinite(g) && g > 0;
                                                                   })))
            throw std::invalid_argument("Invalid spectrum correction");
        powerGains = std::move(gains);
    }

    Analyzer::Analyzer(FFT* transform, int size, double rate, const Options& options, int hop, int div)
        : fft(transform), opt(options), n(size), stride(hop), fs(rate), step(fs / n), enbw(fft                               ? fft->enbw()
                                                                                           : opt.window == Window::Rectangle ? 1.
                                                                                                                             : 1.5),
          divisor(div), weights(n), power(n), video(n), detected(n), history(n)
    {
        if (stride <= 0 || (div != 1 && div != 2))
            throw std::invalid_argument("Invalid spectrum stride");
        if (fft && opt.gpu)
            gpu = std::make_unique<GpuFft>(fft->coefficientsView());
        if (opt.displayBins < 0 || opt.displayBins > n)
            throw std::invalid_argument("Display bins");
        if (fs <= 0 || opt.widthHz <= 0 || opt.vbwHz < 0 || opt.preMs < 0 || opt.preMs > 100 || opt.postMs < 0 || opt.postMs > 100)
            throw std::invalid_argument("Analyseparameter");
        if (opt.vbwHz > 0)
        {
            vbw = std::min(opt.vbwHz, .5 * fs / stride);
            // One-pole filter, exact discrete -3 dB cutoff at the FFT update rate.
            const double x = 1 - std::cos(2 * std::numbers::pi * vbw * stride / fs);
            alpha = std::sqrt(x * x + 2 * x) - x;
        }
        const double low = opt.offsetHz - opt.widthHz / 2, high = opt.offsetHz + opt.widthHz / 2;
        if (low >= -fs / 2 && high <= fs / 2 && opt.widthHz >= step)
        {
            first = maskFirst = n;
            for (int i = 0; i < n; ++i)
            {
                double f = (i - n / 2) * step;
                if (f >= low && f < high)
                {
                    maskFirst = std::min(maskFirst, i);
                    maskEnd = i + 1;
                }
                auto overlap = [&](double center)
                {
                    return std::max(0., std::min(high, center + step / 2) - std::max(low, center - step / 2));
                };
                // The Nyquist bin straddles the two edges of the shifted FFT.
                double width = overlap(f) + (i == 0 ? overlap(fs / 2) : 0);
                if (width > 0)
                {
                    first = std::min(first, i);
                    end = i + 1;
                    weights[i] = float(width / (step * enbw));
                }
            }
        }
        if (opt.trigger)
        {
            if (maskFirst >= maskEnd)
                throw std::invalid_argument("Triggermaske außerhalb des Spans oder schmaler als ein Bin");
            threshold = std::pow(10., opt.thresholdDb / 10);
            post = size_t(std::llround(fs * divisor * opt.postMs / 1000));
            ring.resize(size_t(std::llround(fs * divisor * opt.preMs / 1000)) + (fft ? n : stride * divisor));
        }
        if (opt.persistence)
        {
            hits.resize(columns * levels);
            density.resize(hits.size());
        }
        tail.reserve(n);
    }

    void Analyzer::reset()
    {
        windows = interval = frames = 0;
        cursor = stored = 0;
        hit = {};
        channel = 0;
        capture.reset();
        tail.clear();
        std::fill(hits.begin(), hits.end(), 0.f);
        std::fill(density.begin(), density.end(), 0.f);
    }

    void Analyzer::remember(std::span<const IQ> fresh)
    {
        size_t count = std::min(fresh.size(), ring.size() - cursor);
        std::copy_n(fresh.begin(), count, ring.begin() + cursor);
        std::copy(fresh.begin() + count, fresh.end(), ring.begin());
        cursor = (cursor + fresh.size()) % ring.size();
        stored = std::min(ring.size(), stored + fresh.size());
    }

    bool Analyzer::finish(std::span<const IQ> fresh)
    {
        const size_t total = ring.size() + post;
        auto count = std::min(fresh.size(), total - capture->size());
        capture->insert(capture->end(), fresh.begin(), fresh.begin() + count);
        return capture->size() == total;
    }

    bool Analyzer::process(std::span<const IQ> input, std::span<const float> spectrum)
    {
        if (spectrum.empty())
            fft->measure(input, power);
        else if (!powerGains.empty())
            std::transform(spectrum.begin(), spectrum.end(), powerGains.begin(), power.begin(), std::multiplies<float>());
        else if (spectrum.data() != power.data())
            std::copy(spectrum.begin(), spectrum.end(), power.begin());
        double integrated = 0;
        for (int i = first; i < end; ++i)
            integrated += power[i] * weights[i];
        channel += integrated;
        if (opt.trigger)
        {
            remember(input.last(fft ? (windows ? stride : n) : stride * divisor));
            if (stored == ring.size())
            {
                auto peak = std::max_element(power.begin() + maskFirst, power.begin() + maskEnd);
                if (*peak >= threshold)
                {
                    hit.hitSample = windows * stride * divisor;
                    hit.hitDb = dbfs(*peak);
                    hit.hitOffsetHz = (peak - power.begin() - n / 2) * step;
                    capture = std::make_shared<std::vector<IQ>>();
                    capture->reserve(ring.size() + post);
                    capture->insert(capture->end(), ring.begin() + cursor, ring.end());
                    capture->insert(capture->end(), ring.begin(), ring.begin() + cursor);
                    channel = integrated;
                }
            }
        }
        if (opt.persistence)
        {
            int bins = opt.displayBins ? opt.displayBins : n;
            for (int x = 0; x < columns; ++x)
            {
                int from = x * bins / columns, to = std::max(from + 1, (x + 1) * bins / columns);
                auto firstBin = power.begin() + (n - bins) / 2;
                auto p = *std::max_element(firstBin + from, firstBin + to);
                int y = std::clamp(int(-dbfs(p)), 0, levels - 1);
                ++hits[y * columns + x];
            }
        }
        if (vbw > 0)
        {
            if (!windows)
                video = power;
            else
                for (int i = 0; i < n; ++i)
                    video[i] += float(alpha) * (power[i] - video[i]);
        }
        const auto& values = vbw > 0 ? video : power;
        if (!interval || opt.detector == Detector::Sample)
            detected = values;
        else
            switch (opt.detector)
            {
                case Detector::Peak:
                    for (int i = 0; i < n; ++i)
                        detected[i] = std::max(detected[i], values[i]);
                    break;
                case Detector::Negative:
                    for (int i = 0; i < n; ++i)
                        detected[i] = std::min(detected[i], values[i]);
                    break;
                case Detector::RMS:
                    for (int i = 0; i < n; ++i)
                        detected[i] += values[i];
                    break;
                default:
                    break;
            }
        ++interval;
        ++windows;
        return bool(capture);
    }

    bool Analyzer::pushPower(std::span<const float> linear, std::span<const IQ> iq)
    {
        if (fft || int(linear.size()) != n || (opt.trigger && int(iq.size()) != stride * divisor))
            throw std::invalid_argument("Invalid spectrum packet");
        if (capture)
            return finish(iq);
        return process(iq, linear) && post == 0;
    }

    bool Analyzer::push(std::span<const IQ> block)
    {
        if (!fft)
            throw std::logic_error("Expected external spectrum");
        if (block.empty() || block.size() % n)
            throw std::invalid_argument("IQ block size");
        if (capture)
            return finish(block);
        if (gpu)
        {
            auto source = block;
            if (!tail.empty())
            {
                joined.assign(tail.begin(), tail.end());
                joined.insert(joined.end(), block.begin(), block.end());
                source = joined;
            }
            auto spectra = gpu->batch(source, stride);
            for (size_t i = 0, k = 0; i + n <= source.size(); i += stride, k += n)
                if (process(source.subspan(i, n), spectra.subspan(k, n)))
                    return finish(source.subspan(i + n));
            if (opt.overlap)
                tail.assign(block.end() - stride, block.end());
            return false;
        }
        // Only the one FFT straddling a receive boundary needs a temporary copy.
        if (!tail.empty())
        {
            tail.insert(tail.end(), block.begin(), block.begin() + stride);
            if (process(tail))
                return finish(block.subspan(stride));
        }
        for (size_t i = 0; i + n <= block.size(); i += stride)
            if (process(block.subspan(i, n)))
                return finish(block.subspan(i + n));
        if (opt.overlap)
            tail.assign(block.end() - stride, block.end());
        return false;
    }

    void Analyzer::read(Trace& db, Result& result)
    {
        if (!interval || (capture && capture->size() < ring.size() + post))
            return;
        if (opt.detector == Detector::RMS)
            for (float& x : detected)
                x /= float(interval);
        if (!frames || opt.mode == Mode::Write)
            history = detected;
        else
            for (int i = 0; i < n; ++i)
            {
                if (opt.mode == Mode::Max)
                    history[i] = std::max(history[i], detected[i]);
                if (opt.mode == Mode::Min)
                    history[i] = std::min(history[i], detected[i]);
                if (opt.mode == Mode::Average)
                    history[i] += (detected[i] - history[i]) / float(frames + 1);
            }
        db = capture ? power : history;
        FFT::decibels(db);
        if (capture)
        {
            result = hit;
            result.event = capture;
        }
        if (opt.persistence)
        {
            float decay = frames ? float(std::exp(-interval * stride / (.65 * fs))) : 0.f;
            for (size_t i = 0; i < hits.size(); ++i)
                density[i] = density[i] * decay + (1 - decay) * hits[i] / float(interval);
            result.density = density;
            std::fill(hits.begin(), hits.end(), 0.f);
        }
        result.channelValid = end > first;
        result.channelDb = dbfs(channel / (capture ? 1 : double(interval)));
        result.windows = fft ? windows : windows * (stride / n);
        result.rbwHz = enbw * step;
        result.vbwHz = vbw;
        ++frames;
        interval = 0;
        channel = 0;
    }
} // namespace sa
