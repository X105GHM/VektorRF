#include "demod.h"
#include "digital.h"
#include <algorithm>
#include <numbers>
#include <stdexcept>

namespace audio
{
    namespace
    {
        constexpr double pi = std::numbers::pi;
    }

    Demod::Demod(Mode m, double fs, int widthHz) : mode(m), rate(fs)
    {
        if (!std::isfinite(fs) || fs < 384000. || fs > 62e6 || mode == Mode::Off)
            throw std::invalid_argument("Audio-Abtastrate ungültig");
        intermediate = channelRate(mode);
        if (!widthHz)
            widthHz = modes.at(int(mode)).width;
        if (widthHz <= 0 || widthHz >= intermediate || (sideband(mode) && widthHz > 3600))
            throw std::invalid_argument("Ungültige Kanalbreite");
        decimation = int(rate / 384000.);
        double cutoff = (mode == Mode::WFM ? widthHz * .5 : intermediate * .375) * decimation / rate;
        // At the low channel rate the narrow FIR keeps a fixed transition width.
        const double edge = widthHz * .5 / intermediate;
        const double offset = sideband(m) ? (m == Mode::LSB ? -1 : 1) * (300. + widthHz * .5) / intermediate : 0;
        double gain = 0;
        for (int k = 0; k < channelTaps; k++)
        {
            int n = k - channelTaps / 2;
            double a = 2 * pi * k / (channelTaps - 1);
            double h = (n ? std::sin(2 * pi * edge * n) / (pi * n) : 2 * edge) * (.42 - .5 * std::cos(a) + .08 * std::cos(2 * a));
            passband[k] = float(h) * std::polar(1.f, float(-2 * pi * offset * n));
            gain += h;
        }
        for (auto& h : passband)
            h /= float(gain);
        if (digital(mode))
            decoder = std::make_unique<Digital>(mode);
        for (int p = 0; p < phases; p++)
        {
            double total = 0;
            for (int i = 0; i < taps; i++)
            {
                double x = i - taps / 2 + double(p) / phases;
                double sinc = x == 0 ? 2 * cutoff : std::sin(2 * pi * cutoff * x) / (pi * x);
                double angle = 2 * pi * i / (taps - 1);
                coeff[p][i] = float(sinc * (.42 - .5 * std::cos(angle) + .08 * std::cos(2 * angle)));
                total += coeff[p][i];
            }
            for (float& x : coeff[p])
                x /= float(total);
        }
    }

    Demod::~Demod() = default;

    bool Demod::synced() const
    {
        return decoder && decoder->synced();
    }

    double Demod::levelDb() const
    {
        return 10 * std::log10(std::max(strength, 1e-16f));
    }

    void Demod::filters(bool speechBand, bool squelch, int thresholdDb)
    {
        voice = speechBand;
        gate = squelch;
        threshold = std::pow(10.f, thresholdDb / 10.f);
    }

    void Demod::reset()
    {
        highpass[0] = highpass[1] = lowpass[0] = lowpass[1] = 0;
        strength = opening = 0;
        sum = weighted = carry = previous = {};
        history.fill({});
        delay.fill({});
        pos = 0;
        warmup = channelTaps;
        lastSpeech = 0;
        if (decoder)
            decoder = std::make_unique<Digital>(mode);
        low.fill(0);
        clock = 0;
        count = index = stereoPhase = 0;
        mean = phase = dc = deemphasis = 0;
        peak = .02f;
        valid = false;
    }

    void Demod::push(std::span<const IQ> iq, std::vector<float>& pcm)
    {
        pcm.clear();
        baseband.clear();
        const float d = float(decimation);
        for (IQ z : iq)
        {
            sum += z;
            weighted += sum;
            if (++count != decimation)
                continue;
            count = 0;
            history[index] = history[index + taps] = (carry + weighted) / (d * d);
            carry = sum * d - weighted;
            weighted = sum = {};
            if (++index == taps)
                index = 0;
            clock += intermediate * decimation;
            if (clock < rate)
                continue;
            clock -= rate;
            int p = int(phases * clock / (intermediate * decimation));
            IQ value{};
            for (int k = 0; k < taps; k++)
                value += history[index + k] * coeff[p][k];
            if (mode != Mode::WFM)
            {
                delay[pos] = delay[pos + channelTaps] = value;
                if (++pos == channelTaps)
                    pos = 0;
                value = {};
                if (sideband(mode))
                {
                    for (int k = 0; k < channelTaps; k++)
                        value += delay[pos + k] * passband[k];
                }
                else
                {
                    // A centered channel has real coefficients. Keep tap order
                    // and both I/Q sums, skipping only the zero imaginary terms.
                    for (int k = 0; k < channelTaps; k++)
                        value += delay[pos + k] * passband[k].real();
                }
            }
            strength += .005f * (std::norm(value) - strength);
            if (decoder)
                baseband.push_back(value);
            else
                detect(value, pcm);
        }
        if (decoder)
        {
            decoder->push(baseband, speech);
            for (float v : speech)
            {
                for (int k = 1; k <= 6; k++)
                    emitAudio(std::lerp(lastSpeech, v, k / 6.f), pcm);
                lastSpeech = v;
            }
        }
    }

    void Demod::detect(IQ z, std::vector<float>& pcm)
    {
        if (mode != Mode::WFM && warmup)
        {
            --warmup;
            pcm.push_back(0);
            return;
        }
        float x = 0;
        if (mode == Mode::USB || mode == Mode::LSB)
            x = z.real();
        else if (mode == Mode::AM || mode == Mode::Air)
        {
            float magnitude = std::abs(z);
            mean += .002f * (magnitude - mean);
            x = std::clamp((magnitude - mean) / std::max(mean, 1e-5f), -1.f, 1.f);
        }
        else
        {
            IQ product = z * std::conj(previous);
            previous = z;
            float delta = valid && std::norm(z) > 1e-14f ? std::arg(product) : 0;
            valid = std::norm(z) > 1e-14f;
            if (mode == Mode::PM)
            {
                // Leaky integration of unwrapped phase increments rejects slow carrier drift.
                phase = .995f * phase + delta;
                x = phase;
            }
            else if (mode != Mode::WFM)
                x = delta * float(sampleRate / (2 * pi * (mode == Mode::PMR ? 2500 : 5000)));
            else
            {
                // Broadcast FM, mono, 50 us de-emphasis. Suppress pilot and multiplex before decimation.
                deemphasis += .0799556f * (delta * float(240000 / (2 * pi * 75000)) - deemphasis);
                x = deemphasis;
                for (float& v : low)
                {
                    v += .29f * (x - v);
                    x = v;
                }
                if (++stereoPhase < 5)
                    return;
                stereoPhase = 0;
            }
        }
        emitAudio(x, pcm);
    }

    void Demod::emitAudio(float x, std::vector<float>& pcm)
    {
        dc += .008f * (x - dc);
        x -= dc;
        peak = std::max({std::abs(x), peak * .9999f, .02f});
        // Two-pole Butterworth high/low pass at 300 and 3400 Hz, Fs=48 kHz.
        auto biquad = [](float v, float (&state)[2], float b0, float b1, float a1, float a2)
        {
            float y = b0 * v + state[0];
            state[0] = b1 * v - a1 * y + state[1];
            state[1] = b0 * v - a2 * y;
            return y;
        };
        float band = biquad(x, highpass, .9726139f, -1.9452278f, -1.9444777f, .9459779f);
        band = biquad(band, lowpass, .03734032f, .07468064f, -1.3838904f, .53325165f);
        float target = strength >= threshold ? 1.f : 0.f;
        opening += (target > opening ? .015f : .001f) * (target - opening);
        float y = (voice ? band : x) * (gate ? opening : 1.f);
        pcm.push_back(std::clamp(y / (decoder ? 1.f : peak), -1.f, 1.f));
    }
} // namespace audio
