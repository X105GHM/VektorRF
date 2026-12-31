#pragma once
#include "fft.h"
#include <array>
#include <memory>

namespace audio {
enum class Mode {
    Off,
    AM,
    NFM,
    WFM,
    PM,
    Air,
    PMR,
    Marine,
    USB,
    LSB,
    DMR,
    DStar,
    NXDN48,
    NXDN96,
    P25P1,
    P25P2,
    M17,
    Tetra,
    FreeDV1600,
    FreeDV700D
};
struct ModeInfo {
    const char* id;
    const char* label;
    int width;
    char flag = 0;
};
inline constexpr std::array<ModeInfo, 20> modes{{{"off", "Aus", 0},
                                                 {"am", "AM", 12000},
                                                 {"nfm", "FM schmal", 17000},
                                                 {"wfm", "FM breit", 192000},
                                                 {"pm", "PM", 17000},
                                                 {"air", "Flugfunk AM", 8330},
                                                 {"pmr", "PMR446 FM", 12500},
                                                 {"marine", "Seefunk FM", 25000},
                                                 {"usb", "USB", 2700},
                                                 {"lsb", "LSB", 2700},
                                                 {"dmr", "DMR", 12500, 's'},
                                                 {"dstar", "D-STAR", 6250, 'd'},
                                                 {"nxdn48", "NXDN48", 6250, 'i'},
                                                 {"nxdn96", "NXDN96", 12500, 'n'},
                                                 {"p25", "P25 Phase 1", 12500, '1'},
                                                 {"p25p2", "P25 Phase 2", 12500, '2'},
                                                 {"m17", "M17", 12500, 'z'},
                                                 {"tetra", "TETRA", 25000, 'T'},
                                                 {"freedv1600", "FreeDV 1600", 2700},
                                                 {"freedv700d", "FreeDV 700D", 2700}}};
inline bool digital(Mode m) {
    return m >= Mode::DMR;
}
inline bool sideband(Mode m) {
    return m == Mode::USB || m == Mode::LSB || m >= Mode::FreeDV1600;
}
inline int channelRate(Mode m) {
    return m == Mode::WFM ? 240000 : m == Mode::Tetra ? 72000 : 48000;
}
class Digital;
inline constexpr int sampleRate = 48000;
class Demod {
public:
    Demod(Mode mode, double rate, int widthHz = 0);
    ~Demod();
    bool synced() const;
    double levelDb() const;
    void reset();
    void filters(bool speechBand, bool squelch, int thresholdDb);

    void push(std::span<const IQ> iq, std::vector<float>& pcm);

private:
    // Two cascaded box filters followed by a fractional-delay channel filter.
    static constexpr int taps = 161, phases = 32;
    Mode mode;
    double rate, clock = 0;
    int decimation, intermediate, count = 0, index = 0, stereoPhase = 0;
    IQ sum{}, weighted{}, carry{}, previous{};
    std::array<IQ, 2 * taps> history{};
    std::array<std::array<float, taps>, phases> coeff{};
    std::array<float, 6> low{};
    float mean = 0, phase = 0, dc = 0, peak = .02f, deemphasis = 0;
    bool valid = false, voice = false, gate = false;
    float threshold = 0, strength = 0, opening = 0;
    float highpass[2]{}, lowpass[2]{};
    static constexpr int channelTaps = 161;
    std::array<IQ, channelTaps> passband{};
    std::array<IQ, channelTaps * 2> delay{};
    int pos = 0, warmup = channelTaps;
    std::unique_ptr<Digital> decoder;
    std::vector<IQ> baseband;
    std::vector<float> speech;
    float lastSpeech = 0;
    void detect(IQ z, std::vector<float>& pcm);
    void emitAudio(float x, std::vector<float>& pcm);
};
} // namespace audio
