#include "speaker.h"
#include "dsp/demod.h"
#define NOMINMAX
#include <windows.h>
#include <mmsystem.h>
#include <algorithm>
#include <stdexcept>

namespace audio
{
    struct Speaker::Output
    {
        HWAVEOUT device = nullptr;
        static constexpr int block = 480, buffers = 48;
        short samples[buffers][block]{};
        WAVEHDR headers[buffers]{};
        int next = 0, used = 0, dropped = 0;

        ~Output()
        {
            if (!device)
                return;
            waveOutReset(device);
            for (auto& h : headers)
                if (h.dwFlags & WHDR_PREPARED)
                    waveOutUnprepareHeader(device, &h, sizeof h);
            waveOutClose(device);
        }
    };

    Speaker::Speaker() : out(std::make_unique<Output>())
    {
        WAVEFORMATEX format{WAVE_FORMAT_PCM, 1, sampleRate, 2 * sampleRate, 2, 16, 0};
        if (waveOutOpen(&out->device, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR)
            throw std::runtime_error("Standard-Audioausgang nicht verfügbar (48 kHz mono)");
        for (int i = 0; i < Output::buffers; i++)
        {
            auto& h = out->headers[i];
            h.lpData = reinterpret_cast<char*>(out->samples[i]);
            h.dwBufferLength = sizeof out->samples[i];
            if (waveOutPrepareHeader(out->device, &h, sizeof h) != MMSYSERR_NOERROR)
                throw std::runtime_error("Audiopuffer nicht verfügbar");
        }
    }

    Speaker::~Speaker() = default;

    int Speaker::drops() const
    {
        return out->dropped;
    }

    void Speaker::write(std::span<const float> pcm, int volume)
    {
        float scale = std::clamp(volume, 0, 100) * 240.f;
        for (float v : pcm)
        {
            auto& h = out->headers[out->next];
            if (h.dwFlags & WHDR_INQUEUE)
            {
                out->dropped++;
                return;
            }
            out->samples[out->next][out->used++] = short(scale * std::clamp(v, -1.f, 1.f));
            if (out->used == Output::block)
            {
                if (waveOutWrite(out->device, &h, sizeof h) != MMSYSERR_NOERROR)
                    throw std::runtime_error("Audioausgabe unterbrochen");
                out->used = 0;
                out->next = (out->next + 1) % Output::buffers;
            }
        }
    }
} // namespace audio
