#include "speaker.h"
#include "dsp/demod.h"
#include <alsa/asoundlib.h>
#include <algorithm>
#include <stdexcept>

namespace audio
{
    struct Speaker::Output
    {
        snd_pcm_t* device = nullptr;
        static constexpr int block = 480;
        short samples[block]{};
        int used = 0, dropped = 0;

        ~Output()
        {
            if (device)
            {
                snd_pcm_drop(device);
                snd_pcm_close(device);
            }
        }
    };

    Speaker::Speaker() : out(std::make_unique<Output>())
    {
        if (snd_pcm_open(&out->device, "default", SND_PCM_STREAM_PLAYBACK, SND_PCM_NONBLOCK) < 0 ||
            snd_pcm_set_params(out->device, SND_PCM_FORMAT_S16, SND_PCM_ACCESS_RW_INTERLEAVED, 1, sampleRate, 1, 100000) < 0)
            throw std::runtime_error("ALSA-Audioausgabe nicht verfügbar");
    }

    Speaker::~Speaker() = default;

    int Speaker::drops() const
    {
        return out->dropped;
    }

    void Speaker::write(std::span<const float> pcm, int volume)
    {
        const float scale = std::clamp(volume, 0, 100) * 240.f;
        for (float v : pcm)
        {
            out->samples[out->used++] = short(scale * std::clamp(v, -1.f, 1.f));
            if (out->used != Output::block)
                continue;
            // Never block SDR reception while waiting for the audio device.
            auto n = snd_pcm_writei(out->device, out->samples, Output::block);
            if (n == -EPIPE && snd_pcm_prepare(out->device) >= 0)
                n = snd_pcm_writei(out->device, out->samples, Output::block);
            if (n < 0 && n != -EAGAIN)
                throw std::runtime_error("ALSA-Audioausgabe unterbrochen");
            if (n < Output::block)
                ++out->dropped;
            out->used = 0;
        }
    }
} // namespace audio
