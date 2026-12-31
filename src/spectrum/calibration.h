#pragma once
#include "worker.h"
#include <QSettings>
#include <optional>

namespace sa
{
    // The caller scopes QSettings to the serial number of the configured receiver.
    inline QString calibrationKey(const Frame& f)
    {
        const auto& s = f.settings;
        const auto& a = s.analysis;
        if (s.simulation || s.sweep || a.trigger || !s.capture.isEmpty() || f.failed || f.missing || f.overflows || f.clockErrors ||
            !f.analysis.channelValid || !std::isfinite(f.analysis.channelDb))
            return {};
        if (s.view.points)
        {
            auto key = QString("peak/%1_%2_%3_%4_%5_%6_%7_%8")
                           .arg(s.center, 0, 'f', 1)
                           .arg(s.rate, 0, 'f', 3)
                           .arg(s.gain)
                           .arg(int(a.window))
                           .arg(s.view.radio.groups())
                           .arg(s.view.radio.decimate)
                           .arg(a.offsetHz)
                           .arg(a.widthHz);
            if (s.view.radio.loHz && s.view.radio.loHz != s.center)
                key += QString("_lo%1").arg(s.view.radio.loHz, 0, 'f', 1);
            if (f.edgeBoostDb > 0)
                key += QString("_flat1_%1").arg(s.view.radio.clock, 0, 'f', 3);
            return key;
        }
        return QString("level/%1_%2_%3_%4_%5_%6_%7_%8_%9")
            .arg(s.center, 0, 'f', 1)
            .arg(s.rate, 0, 'f', 1)
            .arg(s.channel)
            .arg(s.gain, 0, 'f', 2)
            .arg(s.bits)
            .arg(s.size)
            .arg(int(a.window))
            .arg(a.offsetHz, 0, 'f', 0)
            .arg(a.widthHz, 0, 'f', 0);
    }

    inline std::optional<double> calibratedDbm(QSettings& prefs, const QString& key, double dbfs)
    {
        if (key.isEmpty())
            return {};
        bool ok = false;
        double correction = prefs.value(key).toDouble(&ok);
        if (!ok || !std::isfinite(correction))
            return {};
        return dbfs + correction;
    }
} // namespace sa
