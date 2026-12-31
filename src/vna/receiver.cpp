#include "receiver.h"
#include "device/reference.h"
#include <QByteArray>
#include <stdexcept>

namespace vna
{
    SweepData Receiver::read(const Config& cfg)
    {
        if (cfg.simulation || cfg.rate() != 2e6 || cfg.points < 65 || cfg.points > 513 || cfg.averages < 4 || cfg.averages > 128 ||
            cfg.gain < 0 || cfg.gain > 60 || !std::isfinite(cfg.center) || cfg.center < 71e6 || cfg.center > 5999e6)
            throw std::invalid_argument("VNA-Empfangseinstellungen ungültig");
        if (radio && config != cfg)
            close();
        if (!radio)
        {
            requireImages();
            char error[512] = {};
            radio.reset(radio_open(boardSerial(), 0, error));
            if (!radio)
                throw std::runtime_error(error);
            config = cfg;
            if (radio_configure_pair(radio.get(), cfg.center - cfg.rate() / 4, cfg.rate(), cfg.gain) < 0)
            {
                std::string message = radio_error(radio.get());
                close();
                throw std::runtime_error(message);
            }
        }
        const size_t discard = 8192, count = discard + cfg.size() * cfg.averages;
        std::vector<IQ> reference(count), response(count);
        double start = 0;
        if (radio_capture_pair(radio.get(), reference.data(), response.data(), count, &start, &latency) < 0 || start <= timestamp)
        {
            std::string message = radio_error(radio.get());
            close();
            throw std::runtime_error(message.empty() ? "RX-Zeit nicht monoton" : message);
        }
        timestamp = start;
        return correlate(cfg, std::span(reference).subspan(discard), std::span(response).subspan(discard));
    }
} // namespace vna
