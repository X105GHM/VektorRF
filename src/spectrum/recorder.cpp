#include "recorder.h"
#include "worker.h"
#include <QDateTime>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStorageInfo>
#include <QFileInfo>
#include <stdexcept>

Recorder::~Recorder() {
    finish();
}

void Recorder::begin(QString path, const Settings& config) {
    finish();
    if (path.isEmpty() || config.sweep || config.analysis.trigger || !config.capture.isEmpty())
        throw std::invalid_argument("REC benötigt Live-Empfang");
    error.clear();
    queue.clear();
    written = 0;
    startTime = -1;
    active = true;
    writer = std::thread(&Recorder::save, this, path, config);
}

void Recorder::fail(QString reason) {
    if (!active)
        return;
    std::lock_guard lock(mutex);
    if (active.exchange(false))
        error = reason;
    changed.notify_one();
}

void Recorder::push(std::span<const IQ> iq, double timestamp) {
    if (!active)
        return;
    std::lock_guard lock(mutex);
    if (!active)
        return;
    if (startTime < 0)
        startTime = timestamp;
    if (queue.size() >= 128) {
        error = "Datenträger zu langsam";
        active = false;
    } else
        queue.emplace_back(iq.begin(), iq.end());
    changed.notify_one();
}

QString Recorder::finish() {
    {
        std::lock_guard lock(mutex);
        active = false;
        changed.notify_one();
    }
    if (writer.joinable())
        writer.join();
    return error;
}

void Recorder::save(QString path, Settings config) {
    auto utc = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    QFile file(path), meta(path + ".json");
    auto stop = [&](QString message) {
        std::lock_guard lock(mutex);
        error = message;
        active = false;
    };
    if (!meta.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        stop(meta.errorString());
        return;
    }
    if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        meta.remove();
        stop(file.errorString());
        return;
    }
    QStorageInfo storage(QFileInfo(path).absolutePath());
    qint64 nextCheck = 0;
    for (;;) {
        std::vector<IQ> block;
        {
            std::unique_lock lock(mutex);
            changed.wait(lock, [&] { return !active || !queue.empty(); });
            if (queue.empty())
                break;
            block = std::move(queue.front());
            queue.pop_front();
        }
        if (written >= nextCheck) {
            storage.refresh();
            if (storage.isValid() && storage.bytesAvailable() >= 0 &&
                storage.bytesAvailable() < 512ll * 1024 * 1024) {
                stop("Aufnahme gestoppt. Weniger als 512 MiB frei.");
                break;
            }
            nextCheck = written + 8 * 1024 * 1024;
        }
        qint64 bytes = qint64(block.size() * sizeof(IQ));
        if (file.write(reinterpret_cast<const char*>(block.data()), bytes) != bytes) {
            auto message = file.errorString();
            file.resize(written * qint64(sizeof(IQ)));
            stop(message);
            break;
        }
        written += block.size();
    }
    if (!file.flush())
        stop(file.errorString());
    file.close();
    QJsonObject description{{"format", "cf32_le"},
                            {"opened_utc", utc},
                            {"first_device_s", startTime},
                            {"center_hz", config.center},
                            {"rate_sps", config.rate},
                            {"span_requested_hz", config.span},
                            {"rx", config.channel},
                            {"gain_db", config.gain},
                            {"usb_bits", config.bits},
                            {"samples", written.load()},
                            {"error", error},
                            {"source", config.simulation ? "test" : "B220 Mini"}};
    auto data = QJsonDocument(description).toJson();
    if (meta.write(data) != data.size() || !meta.flush())
        stop("Metadaten unvollständig");
}
