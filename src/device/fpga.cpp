#include "fpga.h"
#include "reference.h"
#include <uhd/usrp/multi_usrp.hpp>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <thread>

namespace vrf
{
    namespace
    {
        constexpr uint64_t signature = 0x0001000131465256ULL;
        constexpr char reducedHash[] = "ed1f7a8a8878e7fb12934ab930c6f6fb9d7ddcaf645f8c188efdfdeefa311346";
        constexpr char imageHash[] = "cc48e0a76c4889455b6f45a9faef64f870fc543e1aa081fc9762a98f9e0a88e5";

        void check(bool valid, const char* why)
        {
            if (!valid)
                throw std::runtime_error(why);
        }

        std::string checkedImage()
        {
            requireImages();
            QDir images(qEnvironmentVariable("UHD_IMAGES_DIR"));
            QDir bitstreams(images.absoluteFilePath("../../fpga"));
            const bool reduced = bitstreams.exists("vectorrf_reduced.bin");
            QFile f(QDir::cleanPath(bitstreams.absoluteFilePath(reduced ? "vectorrf_reduced.bin" : "vectorrf_mixed.bin")));
            check(f.open(QIODevice::ReadOnly) &&
                      QCryptographicHash::hash(f.readAll(), QCryptographicHash::Sha256).toHex() == (reduced ? reducedHash : imageHash),
                "Geprüftes FPGA-Image fehlt oder weicht ab");
            return QDir::toNativeSeparators(f.fileName()).toStdString();
        }
    } // namespace

    Sequence::Sequence(Config config) : cfg(config), step(std::llround(config.clock * config.packetSeconds()))
    {
    }

    void Sequence::accept(const Spectrum& packet)
    {
        check(packet.frames == cfg.groups() && packet.divisor == (cfg.decimate ? 2 : 1) && packet.rectangular == cfg.rectangular,
            "Unerwarteter FPGA-Modus");
        check(packet.dropped == 0 && packet.sequence == seq && (!started || packet.ticks == nextTick), "FPGA-Paketverlust oder Zeitsprung");
        started = true;
        ++seq;
        nextTick = packet.ticks + step;
    }

    struct Receiver::State
    {
        uhd::usrp::multi_usrp::sptr radio;
        uhd::wb_iface::sptr regs;
        uhd::rx_streamer::sptr stream;
        double rate = 0, center = 0, gain = -1, clock = clockHz, lo = 0, actualLo = 0;
    };

    Receiver::Receiver() : state(std::make_unique<State>())
    {
        auto path = checkedImage();
        uhd::device_addr_t args("type=b200,name=LibreSDR_B220mini");
        args["serial"] = boardSerial();
        const auto devices = uhd::device::find(args);
        check(devices.size() == 1 && devices[0].get("name", "") == "LibreSDR_B220mini" && devices[0].get("serial", "") == boardSerial(),
            "B220 Mini fehlt oder ist belegt");
        args["fpga"] = path;
        args["num_recv_frames"] = "256";
        args["enable_user_regs"] = "1";
        args["master_clock_rate"] = "32000000";
        state->radio = uhd::usrp::multi_usrp::make(args);
        state->regs = state->radio->get_user_settings_iface(0);
        check(bool(state->regs), "VRF1 fehlt");
        auto id = state->regs->peek64(8);
        check(id == signature && state->regs->peek32(0) == 0, "VRF1 fehlt oder RX0 bereits belegt");
        state->radio->set_rx_antenna("RX2", 0);
    }

    Receiver::~Receiver() = default;

    double Receiver::clock() const
    {
        return state->clock;
    }

    void Receiver::stream(Config c, const std::function<bool()>& enabled, const StreamSink& onPacket, bool single)
    {
        check(
            supported(c.rate, c.clock) && c.gain >= 0 && c.gain <= 70 && c.center >= 70e6 && c.center <= 6e9, "Empfangsparameter ungültig");
        check(!c.withIq || (c.rate <= 16e6 && c.rate * 2 <= c.clock && !c.longPeak && !single),
            "IQ und Spektrum erfordern den kombinierten Empfangspfad bis 16 MS/s");
        if (!enabled())
            return;
        auto& radio = state->radio;
        auto& regs = state->regs;
        if (state->clock != c.clock || state->rate != c.rate)
            state->stream.reset();
        if (state->clock != c.clock)
        {
            radio->set_master_clock_rate(c.clock);
            state->clock = c.clock;
            state->rate = 0;
            state->gain = -1;
        }
        bool settle = state->rate != c.rate || state->gain != c.gain;
        if (state->rate != c.rate)
            radio->set_rx_rate(c.rate, 0);
        const double lo = c.loHz ? c.loHz : c.center;
        check(lo >= 70e6 && lo <= 6e9 && std::abs(lo - c.center) + c.rate / 2 <= c.clock / 2 + .01,
            "Digitaler Zoom außerhalb des Empfangsbereichs");
        if (state->center != c.center || state->lo != lo || settle)
        {
            uhd::tune_request_t tune(c.center, lo - c.center);
            const auto result = radio->set_rx_freq(tune, 0);
            // The analog PLL rounds its target. The DDC corrects that residual.
            // On digital zoom compare against the realized LO of the previous view.
            check(std::abs(result.target_rf_freq - lo) < 2 && std::abs(result.actual_rf_freq - result.actual_dsp_freq - c.center) < 2,
                "Abstimmung außerhalb der Frequenzvorgabe");
            if (c.loHz && state->lo == lo)
                check(std::abs(result.actual_rf_freq - state->actualLo) < 2, "LO beim Zoom verändert");
            state->lo = lo;
            state->actualLo = result.actual_rf_freq;
        }
        if (state->gain != c.gain)
            radio->set_rx_gain(c.gain, 0);
        state->center = c.center;
        state->gain = c.gain;
        state->rate = c.rate;
        // A frequency-only sweep can reuse the same UHD queues and buffers.
        auto& stream = state->stream;
        if (!stream)
        {
            uhd::stream_args_t format("sc16", "sc16");
            format.channels = {0};
            stream = radio->get_rx_stream(format);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(settle ? 35 : 1));
        for (int i = 0; i < 50 && !radio->get_rx_sensor("lo_locked", 0).to_bool(); ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        check(std::abs(radio->get_master_clock_rate() - c.clock) < 2 && std::abs(radio->get_rx_rate(0) - c.rate) < 2 &&
                  std::abs(radio->get_rx_freq(0) - c.center) < 2 && radio->get_rx_sensor("lo_locked", 0).to_bool(),
            "Empfangstakt oder LO nicht eingerastet");
        const uint32_t mode =
            0x56520100u | unsigned(c.decimate) | (unsigned(c.longPeak) << 1) | (unsigned(c.rectangular) << 2) | (unsigned(c.withIq) << 3);
        Sequence sequence(c);
        bool active = false;
        auto finish = [&]
        {
            if (active)
            {
                stream->issue_stream_cmd(uhd::stream_cmd_t(uhd::stream_cmd_t::STREAM_MODE_STOP_CONTINUOUS));
                active = false;
                // Keep the old format selected until its last USB transfer has
                // drained. A same-frequency restart may otherwise see its EOB.
                std::vector<uint32_t> tail(stream->get_max_num_samps());
                uhd::rx_metadata_t md;
                // Slow transforms may be silent for longer than 25 ms between
                // packets. Drain the old burst before arming another tuning.
                const double drainTimeout = .025 + c.packetSeconds();
                for (int i = 0; i < 512; ++i)
                {
                    stream->recv(tail.data(), tail.size(), md, drainTimeout, true);
                    if (md.end_of_burst || md.error_code == uhd::rx_metadata_t::ERROR_CODE_TIMEOUT)
                        break;
                }
            }
            regs->poke32(0, 0);
            check(regs->peek32(0) == 0, "IQ-Rückschaltung fehlgeschlagen");
        };
        try
        {
            regs->poke32(0, mode);
            check(regs->peek32(0) == mode, "FPGA-Modus nicht übernommen");
            uhd::stream_cmd_t start(
                single ? uhd::stream_cmd_t::STREAM_MODE_NUM_SAMPS_AND_DONE : uhd::stream_cmd_t::STREAM_MODE_START_CONTINUOUS);
            if (single)
                start.num_samps = 2 * (packetBytes / 4);
            start.stream_now = true;
            stream->issue_stream_cmd(start);
            active = true;
            const size_t rawCount = c.withIq ? bins * c.groups() * (c.decimate ? 2 : 1) : 0;
            std::vector<uint32_t> words(rawCount + packetBytes / 4);
            std::vector<IQ> iq(rawCount);
            while (enabled())
            {
                uhd::rx_metadata_t md;
                size_t n = stream->recv(words.data(), words.size(), md, std::max(1.5, 3 * c.packetSeconds()));
                if (!enabled())
                    break;
                if (md.error_code != uhd::rx_metadata_t::ERROR_CODE_NONE)
                    throw std::runtime_error(md.strerror());
                if (n != words.size())
                    throw std::runtime_error("Unvollständiges Spektrumpaket (" + std::to_string(n) + "/" + std::to_string(words.size()) +
                                             (md.end_of_burst ? ", EOB)" : ")"));
                for (size_t i = 0; i < rawCount; i++)
                    iq[i] = IQ(int16_t(words[i]) / 32768.f, int16_t(words[i] >> 16) / 32768.f);
                // UHD sc16 host memory holds I then Q. VRF1 words use I in the high half.
                auto payload = std::span(words).subspan(rawCount);
                for (auto& w : payload)
                    w = (w << 16) | (w >> 16);
                auto packet = Decoder::decode({reinterpret_cast<const uint8_t*>(payload.data()), packetBytes});
                sequence.accept(packet);
                if (single && packet.sequence == 0)
                    continue; // settle after retuning
                if (single)
                    active = false;
                if (!onPacket(packet, iq) || single)
                    break;
            }
        }
        catch (...)
        {
            finish();
            throw;
        }
        finish();
    }

    void receive(Config c, std::stop_token stop, const Sink& onPacket)
    {
        Receiver receiver;
        receiver.stream(
            c,
            [&]
            {
                return !stop.stop_requested();
            },
            [&](const Spectrum& packet, std::span<const IQ>)
            {
                return onPacket(packet);
            });
    }
} // namespace vrf
