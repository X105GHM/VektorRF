#include "stream.h"
#include "device/radio.h"
#include "device/reference.h"
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <algorithm>
#include <memory>
#include <stdexcept>

namespace protocol
{
    Stream::Stream(int channel, int gain, QString path)
        : worker(
              [this, channel, gain, path](std::stop_token stop)
              {
                  try
                  {
                      run(stop, channel, gain, path);
                  }
                  catch (const std::exception& e)
                  {
                      std::lock_guard lock(mutex);
                      data.error = QString::fromUtf8(e.what());
                  }
                  std::lock_guard lock(mutex);
                  data.done = true;
              })
    {
    }

    Snapshot Stream::poll()
    {
        std::lock_guard lock(mutex);
        auto frames = std::move(data.frames);
        data.frames.clear();
        auto out = data;
        out.frames = std::move(frames);
        return out;
    }

    void Stream::run(std::stop_token stop, int channel, int gain, const QString& path)
    {
        if (channel < 1 || channel > 13 || gain < 0 || gain > 60)
            throw std::invalid_argument("Kanal oder Gain ungültig");
        Dsss decoder;
        double rate = decoder.rate(), db = gain, hz = (2407 + 5 * channel) * 1e6;
        std::unique_ptr<Radio, decltype(&radio_close)> radio(nullptr, radio_close);
        QFile file(path);
        auto check = [&](int rc)
        {
            if (rc < 0)
                throw std::runtime_error(radio_error(radio.get()));
        };
        if (path.isEmpty())
        {
            requireImages();
            char error[512] = {};
            radio.reset(radio_open(boardSerial(), 8176, error));
            if (!radio)
                throw std::runtime_error(error);
            check(radio_configure(radio.get(), 0, &rate, &db, 8));
            if (std::abs(rate - decoder.rate()) > 1)
                throw std::runtime_error("22 MS/s nicht verfügbar");
            check(radio_tune(radio.get(), &hz));
            check(radio_start(radio.get(), 0));
        }
        else
        {
            static const QRegularExpression parameters("_(\\d+)Hz_(\\d+)sps_", QRegularExpression::CaseInsensitiveOption);
            auto match = parameters.match(QFileInfo(path).fileName());
            if (match.hasMatch() && (std::abs(match.captured(2).toDouble() - rate) > 1 || std::abs(match.captured(1).toDouble() - hz) > 1))
                throw std::runtime_error("IQ-Datei passt nicht zu 22 MS/s und dem gewählten WLAN-Kanal");
            if (!file.open(QIODevice::ReadOnly))
                throw std::runtime_error(file.errorString().toStdString());
            if (!file.size() || file.size() % sizeof(IQ))
                throw std::runtime_error("Ungültige CF32-Dateigröße");
        }

        std::vector<IQ> buffer(32768);
        double expected = -1;
        FFT fft(256);
        Trace spectrum(256), average(256);
        bool first = true;
        while (!stop.stop_requested())
        {
            double stamp = 0;
            int n = 0;
            if (radio)
            {
                n = radio_read(radio.get(), buffer.data(), buffer.size(), &stamp);
                check(n);
                if (!n || (expected >= 0 && std::llround((stamp - expected) * rate) != 0))
                {
                    decoder.reset();
                    std::lock_guard lock(mutex);
                    data.gaps++;
                    expected = -1;
                    if (!n)
                        continue;
                }
            }
            else
            {
                if (file.atEnd())
                    break;
                stamp = double(file.pos()) / (sizeof(IQ) * rate);
                auto count = file.read(reinterpret_cast<char*>(buffer.data()), buffer.size() * sizeof(IQ));
                if (count <= 0 || count % sizeof(IQ))
                    throw std::runtime_error("CF32-Lesefehler");
                n = int(count / sizeof(IQ));
                for (int i = 0; i < n; i++)
                    if (!std::isfinite(std::norm(buffer[i])))
                        throw std::runtime_error("CF32 enthält ungültige IQ-Werte");
            }
            expected = stamp + n / rate;
            auto iq = std::span(buffer).first(n);
            auto block = decoder.feed(iq, stamp, channel);
            // Power occupancy above -45 dBFS in complete 256-sample windows.
            int busy = 0;
            for (int i = 0; i + 256 <= n; i += 256)
            {
                float energy = 0;
                for (auto v : iq.subspan(i, 256))
                    energy += std::norm(v);
                busy += energy > 256 * 3.16227766e-5f;
            }
            if (n >= 256)
            {
                fft.measure(iq.first(256), spectrum);
                for (size_t i = 0; i < average.size(); i++)
                    average[i] = first ? spectrum[i] : .97f * average[i] + .03f * spectrum[i];
                first = false;
            }
            std::lock_guard lock(mutex);
            data.samples += n;
            data.busy += busy;
            data.windows += n / 256;
            data.spectrum = average;
            data.headers += block.headers;
            if (!block.constellation.empty())
                data.constellation = std::move(block.constellation);
            for (auto& f : block.frames)
            {
                if (data.frames.size() >= 4096)
                    data.dropped++;
                else
                    data.frames.push_back(std::move(f));
            }
        }
    }
} // namespace protocol
