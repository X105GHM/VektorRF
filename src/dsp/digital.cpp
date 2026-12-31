#include "digital.h"
#include "device/profile.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QTcpServer>
#include <QTcpSocket>
#include <QtEndian>
#include <codec2/freedv_api.h>
#include <algorithm>
#include <chrono>
#include <stdexcept>

namespace audio
{
    namespace
    {
        using Clock = std::chrono::steady_clock;
        #ifdef Q_OS_WIN
            constexpr auto decoderPath = "digital/bin/dsd-neo.exe";
            constexpr auto decoderHash = "83caabd7350a5009b148d2907baa78dbdffbe32f50d16e813a4093f58b48ab6d";
        #else
            constexpr auto decoderPath = "digital/bin/dsd-neo";
            constexpr auto decoderHash = "a1353f032e895f9e03ece5c1279eb4fe1d784797634a8a4da2f59e89ce6017dd";
        #endif
    } // namespace

    struct Digital::State
    {
        std::unique_ptr<freedv, decltype(&freedv_close)> modem{nullptr, freedv_close};
        std::vector<short> input, output;
        int phase = 0, required = 0, channels = 1;
        float peak = .001f;
        QTcpServer server;
        QTcpSocket* stream = nullptr;
        QProcess decoder;
        QByteArray pending;
        Clock::time_point lastAudio{};

        ~State()
        {
            if (stream)
                stream->abort();
            if (decoder.state() != QProcess::NotRunning)
            {
                decoder.kill();
                decoder.waitForFinished(1500);
            }
        }
    };

    Digital::Digital(Mode mode) : state(std::make_unique<State>())
    {
        auto& s = *state;
        if (mode == Mode::FreeDV1600 || mode == Mode::FreeDV700D)
        {
            s.modem.reset(freedv_open(mode == Mode::FreeDV1600 ? FREEDV_MODE_1600 : FREEDV_MODE_700D));
            auto* m = s.modem.get();
            if (!m || freedv_get_modem_sample_rate(m) != 8000 || freedv_get_speech_sample_rate(m) != 8000)
                throw std::runtime_error("FreeDV-Modus nicht verfügbar");
            freedv_set_squelch_en(m, true);
            s.input.reserve(freedv_get_n_max_modem_samples(m));
            s.output.resize(freedv_get_n_max_speech_samples(m));
            s.required = freedv_nin(m);
            return;
        }
        const auto& spec = modes.at(int(mode));
        if (!spec.flag)
            throw std::invalid_argument("Digitalmodus fehlt");
        s.channels = mode == Mode::DMR || mode == Mode::P25P2 ? 2 : 1;
        QFile exe(hardwareDirectory().absoluteFilePath(decoderPath));
        if (!exe.open(QIODevice::ReadOnly) || QCryptographicHash::hash(exe.readAll(), QCryptographicHash::Sha256).toHex() != decoderHash)
            throw std::runtime_error("Geprüftes DSD-neo fehlt oder weicht ab.");
        exe.close();
        if (!s.server.listen(QHostAddress::LocalHost, 0))
            throw std::runtime_error("Lokaler IQ-Kanal nicht verfügbar");
        const auto source = QString("iqtcp:127.0.0.1:%1:%2:cf32").arg(s.server.serverPort()).arg(channelRate(mode));
        s.decoder.setStandardErrorFile(QProcess::nullDevice());
        s.decoder.setStandardInputFile(QProcess::nullDevice());
        s.decoder.setWorkingDirectory(QFileInfo(exe).absolutePath());
        #ifdef Q_OS_WIN
            s.decoder.setCreateProcessArgumentsModifier(
                [](auto* a)
                {
                    a->flags |= 0x08000000;
                }); // CREATE_NO_WINDOW
        #else
            auto env = QProcessEnvironment::systemEnvironment();
            env.insert("LD_LIBRARY_PATH", QFileInfo(exe).absolutePath() + "/../lib:" + env.value("LD_LIBRARY_PATH"));
            s.decoder.setProcessEnvironment(env);
        #endif
        s.decoder.start(exe.fileName(), {"--frontend", "none", QString("-f") + QChar(spec.flag), "-i", source, "-o", "-"});
        if (!s.decoder.waitForStarted(2000) || !s.server.waitForNewConnection(3500))
            throw std::runtime_error("DSD-neo konnte den lokalen IQ-Kanal nicht öffnen");
        s.stream = s.server.nextPendingConnection();
        s.server.close();
        s.stream->setSocketOption(QAbstractSocket::LowDelayOption, 1);
    }

    Digital::~Digital() = default;

    bool Digital::synced() const
    {
        return state->modem ? freedv_get_sync(state->modem.get()) != 0 : Clock::now() - state->lastAudio < std::chrono::milliseconds(400);
    }

    void Digital::push(std::span<const IQ> channel, std::vector<float>& speech)
    {
        auto& s = *state;
        speech.clear();
        if (auto* m = s.modem.get())
        {
            // USB channel is already band limited below 4 kHz.
            for (IQ z : channel)
            {
                if (++s.phase < 6)
                    continue;
                s.phase = 0;
                s.peak = std::max({std::abs(z.real()), s.peak * .9997f, .00001f});
                s.input.push_back(short(14000 * z.real() / s.peak));
                if (int(s.input.size()) < s.required)
                    continue;
                int n = freedv_rx(m, s.output.data(), s.input.data());
                if (freedv_get_sync(m))
                    for (int i = 0; i < n; ++i)
                        speech.push_back(s.output[i] / 32768.f);
                s.input.clear();
                s.required = freedv_nin(m);
            }
            return;
        }
        if (s.decoder.state() == QProcess::NotRunning || s.stream->state() != QAbstractSocket::ConnectedState)
            throw std::runtime_error("Digitaldecoder beendet");
        if (s.stream->bytesToWrite() > qint64(channel.size_bytes()) + 2 * 72000 * 8)
            throw std::runtime_error("Digitaldecoder zu langsam");
        if (!channel.empty())
        {
            qint64 bytes = qint64(channel.size_bytes());
            if (s.stream->write(reinterpret_cast<const char*>(channel.data()), bytes) != bytes)
                throw std::runtime_error("IQ-Übergabe unterbrochen");
            s.stream->flush();
        }
        s.decoder.waitForReadyRead(0);
        s.pending += s.decoder.readAllStandardOutput();
        const int stride = 2 * s.channels;
        qsizetype used = 0;
        while (used + stride <= s.pending.size())
        {
            const auto* p = s.pending.constData() + used;
            int v = qFromLittleEndian<qint16>(p);
            if (s.channels == 2)
                v = (v + qFromLittleEndian<qint16>(p + 2)) / 2;
            speech.push_back(v / 32768.f);
            used += stride;
        }
        s.pending.remove(0, used);
        if (!speech.empty())
            s.lastAudio = Clock::now();
    }
} // namespace audio
