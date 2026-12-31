#include "local_api.h"
#include <QDir>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QTimer>
#include <QPointer>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <cmath>

namespace api
{
    namespace
    {
        constexpr int maxRequest = 8192, maxClients = 6;
        const QStringList detectors{"peak", "negative", "rms", "sample"};
        const QStringList corrections{"auto", "off", "guard"};
        const QStringList traces{"write", "max", "min", "average"};

        QByteArray encode(QJsonObject body)
        {
            body.insert("version", 1);
            return QJsonDocument(body).toJson(QJsonDocument::Compact) + '\n';
        }

        void sendReply(QLocalSocket* client, const QByteArray& bytes)
        {
            if (client->state() != QLocalSocket::ConnectedState)
                return;
            if (client->write(bytes) != bytes.size())
            {
                client->abort();
                return;
            }
            client->disconnectFromServer();
        }

        QJsonObject status(const State& st, Access access)
        {
            const auto& s = st.settings;
            QJsonObject out{{"access", access == Access::Control ? "control" : "read"}, {"active", st.active},
                {"running", s.running && st.active}, {"ready", st.frame != nullptr}, {"busy", st.busy}, {"recording", st.recording},
                {"simulation", s.simulation}, {"run_id", st.runId}, {"center_hz", s.center}, {"span_hz", s.span}, {"gain_db", s.gain},
                {"flatness", corrections.at(int(s.view.flatness))}, {"sweep", s.sweep}, {"sample_rate_hz", s.rate}, {"fft_size", s.size},
                {"window", s.analysis.window == Window::Rectangle ? "rectangle" : "hann"},
                {"detector", s.sweep ? "peak" : detectors.at(int(s.analysis.detector))},
                {"trace", s.sweep ? "write" : traces.at(int(s.analysis.mode))}, {"demod", audio::modes.at(int(s.audioMode)).id}};
            if (!st.error.isEmpty())
                out["error"] = st.error;
            if (!st.frame)
                return out;
            const Frame& f = *st.frame;
            const double step = (f.high - f.low) / f.db.size();
            out["frame_id"] = st.frameId;
            out["received_ms"] = st.receivedMs;
            out["points"] = qint64(f.db.size());
            out["start_hz"] = f.low;
            out["stop_hz"] = f.high;
            out["first_bin_hz"] = f.low + (s.sweep ? .5 * step : 0.);
            out["bin_hz"] = step;
            out["edge_boost_db"] = f.edgeBoostDb;
            if (!s.simulation)
            {
                const auto& c = f.settings.view.radio;
                out["clock_hz"] = c.clock;
                out["oversampling"] = qRound(c.clock / c.bandwidth());
                out["guard_bins"] = f.settings.view.guardBins();
            }
            out["rbw_hz"] = f.analysis.rbwHz;
            out["vbw_hz"] = f.analysis.vbwHz;
            if (st.markerHz > 0)
                out["marker_hz"] = st.markerHz;
            if (s.sweep)
                out["pass"] = f.pass;
            out["fft_per_s"] = f.fftPerSec;
            out["overflows"] = f.overflows;
            out["missing_samples"] = f.missing;
            out["clock_errors"] = f.clockErrors;
            if (f.analysis.channelValid && !s.sweep)
            {
                out["channel_dbfs"] = f.analysis.channelDb;
                out["channel_width_hz"] = s.analysis.widthHz;
                out["channel_offset_hz"] = s.analysis.offsetHz;
            }
            return out;
        }

        QByteArray serialize(QJsonObject out, const Trace& bins, int limit)
        {
            if (!limit)
            {
                QJsonArray db;
                for (float v : bins)
                    db.append(v);
                out["dbfs"] = db;
            }
            else
            {
                std::vector<size_t> peaks;
                for (size_t i = 0; i < bins.size(); ++i)
                    if (std::isfinite(bins[i]) && (!i || bins[i] > bins[i - 1]) && (i + 1 == bins.size() || bins[i] >= bins[i + 1]))
                        peaks.push_back(i);
                size_t n = std::min(size_t(limit), peaks.size());
                std::partial_sort(peaks.begin(), peaks.begin() + n, peaks.end(),
                    [&](size_t a, size_t b)
                    {
                        return bins[a] == bins[b] ? a < b : bins[a] > bins[b];
                    });
                QJsonArray list;
                for (size_t i = 0; i < n; ++i)
                {
                    auto k = peaks[i];
                    double hz = out["first_bin_hz"].toDouble() + k * out["bin_hz"].toDouble();
                    list.append(QJsonObject{{"bin", qint64(k)}, {"hz", hz}, {"dbfs", bins[k]}});
                }
                out["peaks"] = list;
            }
            return encode({{"result", out}});
        }
    } // namespace

    LocalApi::LocalApi(QString endpoint) : name(std::move(endpoint)), lock(QDir::temp().filePath(name + ".lock"))
    {
        server.setSocketOptions(QLocalServer::UserAccessOption);
        server.setMaxPendingConnections(maxClients);
        pool.setMaxThreadCount(2);
        connect(&server, &QLocalServer::newConnection, this, &LocalApi::accept);
    }

    LocalApi::~LocalApi()
    {
        setAccess(Access::Off);
    }

    QString LocalApi::setAccess(Access mode)
    {
        if (mode == access)
            return {};
        if (mode == Access::Off)
        {
            access = mode;
            server.close();
            const auto open = clients;
            for (auto* socket : open)
                socket->abort();
            lock.unlock();
            return {};
        }
        if (!server.isListening())
        {
            if (!lock.tryLock(0))
                return "API bereits belegt";
            #ifndef Q_OS_WIN
                QLocalServer::removeServer(name);
            #endif
            if (!server.listen(name))
            {
                lock.unlock();
                return server.errorString();
            }
        }
        access = mode;
        return {};
    }

    void LocalApi::accept()
    {
        while (auto* socket = server.nextPendingConnection())
        {
            if (clients.size() >= maxClients || access == Access::Off)
            {
                socket->abort();
                socket->deleteLater();
                continue;
            }
            clients.insert(socket);
            socket->setReadBufferSize(maxRequest + 1);
            connect(socket, &QLocalSocket::disconnected, this,
                [this, socket]
                {
                    clients.remove(socket);
                    socket->deleteLater();
                });
            QTimer::singleShot(5000, socket,
                [socket]
                {
                    socket->abort();
                });
            auto receive = [this, socket, handled = false]() mutable
            {
                if (handled || socket->state() != QLocalSocket::ConnectedState ||
                    (!socket->canReadLine() && socket->bytesAvailable() <= maxRequest))
                    return;
                handled = true;
                request(socket, socket->readAll());
            };
            connect(socket, &QLocalSocket::readyRead, socket, receive);
            if (socket->bytesAvailable())
                QMetaObject::invokeMethod(socket, "readyRead", Qt::QueuedConnection);
        }
    }

    void LocalApi::request(QLocalSocket* client, const QByteArray& line)
    {
        auto fail = [client](QString code, QString message)
        {
            sendReply(client, encode({{"error", QJsonObject{{"code", code}, {"message", message}}}}));
        };
        if (line.size() > maxRequest || !line.endsWith('\n') || line.count('\n') != 1)
            return fail("bad_request", "Expected one line of JSON, up to 8192 bytes");
        const auto req = QJsonDocument::fromJson(line).object();
        const QString method = req["method"].toString();
        if (method.isEmpty() || (req.contains("params") && !req["params"].isObject()) || req.size() != 1 + int(req.contains("params")))
            return fail("bad_request", "Expected method and optional params object");
        const auto p = req["params"].toObject();
        const bool write = method == "configure" || method == "start" || method == "stop";
        if (!write && method != "status" && method != "spectrum" && method != "peaks")
            return fail("unknown_method", "Unknown API method");
        if (access == Access::Off || (write && access != Access::Control))
            return fail("read_only", "Enable API control in VectorRF");
        if (method != "configure" && method != "peaks" && method != "spectrum" && !p.isEmpty())
            return fail("invalid_params", "This method takes no parameters");
        const auto st = state();
        if (method == "status")
            return sendReply(client, encode({{"result", status(st, access)}}));
        if (!st.active)
            return fail("inactive", "Select the live spectrum tab");
        if (!write)
        {
            const int limit = method == "peaks" ? (p.contains("limit") ? p["limit"].toInt(-1) : 10) : 0;
            if (method == "peaks" && (limit < 1 || limit > 100 || p.size() != int(p.contains("limit"))))
                return fail("invalid_params", "limit must be an integer from 1 to 100");
            int offset = 0, count = 0;
            if (method == "spectrum" && !p.isEmpty())
            {
                offset = p.contains("offset") ? p["offset"].toInt(-1) : 0;
                count = p["count"].toInt(-1);
                if (offset < 0 || count < 1 || count > 16384 || p.size() != 1 + int(p.contains("offset")))
                    return fail("invalid_params", "Expected count in 1..16384 and optional offset >= 0");
            }
            if (!st.frame)
                return fail("not_ready", "No complete trace for this acquisition");
            if (pending >= maxClients)
                return fail("busy", "Retry when other requests have finished");
            const auto& bins = st.frame->db;
            if (size_t(offset) >= bins.size())
                return fail("invalid_params", "Offset outside trace");
            auto meta = status(st, access);
            if (count)
                meta["offset"] = offset;
            auto last = count ? std::min(bins.size(), size_t(offset) + count) : bins.size();
            auto* watcher = new QFutureWatcher<QByteArray>(this);
            ++pending;
            connect(watcher, &QFutureWatcher<QByteArray>::finished, this,
                [this, watcher, socket = QPointer(client)]
                {
                    --pending;
                    if (socket)
                        sendReply(socket, watcher->result());
                    watcher->deleteLater();
                });
            watcher->setFuture(QtConcurrent::run(&pool, serialize, meta, Trace(bins.begin() + offset, bins.begin() + last), limit));
            return;
        }
        if (st.busy)
            return fail("busy", "Receiver is busy with a protected operation");
        const auto& s = st.settings;
        Change c{s.center, s.span, int(s.gain), s.analysis.window, -1, s.analysis.detector, s.analysis.mode, s.view.flatness};
        if (method == "configure")
        {
            if (p.isEmpty())
                return fail("invalid_params", "Provide a receiver setting");
            for (auto i = p.begin(); i != p.end(); ++i)
            {
                const QString key = i.key();
                const auto v = i.value();
                if (key == "center_hz")
                    c.center = v.toDouble(-1);
                else if (key == "span_hz")
                    c.span = v.toDouble(-1);
                else if (key == "gain_db")
                    c.gain = v.toInt(-1);
                else if (key == "window" && v.toString() == "hann")
                    c.window = Window::Hann;
                else if (key == "window" && v.toString() == "rectangle")
                    c.window = Window::Rectangle;
                else if (key == "points" && QList<int>{0, 2048, 4096, 8192, 16384}.contains(v.toInt(-1)))
                    c.points = v.toInt();
                else if (key == "detector" && detectors.contains(v.toString()))
                    c.detector = sa::Detector(detectors.indexOf(v.toString()));
                else if (key == "flatness" && corrections.contains(v.toString()))
                    c.flatness = sa::Flatness(corrections.indexOf(v.toString()));
                else if (key == "trace" && traces.contains(v.toString()))
                    c.trace = sa::Mode(traces.indexOf(v.toString()));
                else
                    return fail("invalid_params", "Invalid setting: " + key.left(64));
            }
            if (c.gain < 0 || c.gain > 70 || c.span < 1 || c.span > 5930e6 || c.center - c.span / 2 < 70e6 || c.center + c.span / 2 > 6e9)
                return fail("invalid_params", "Check frequency range (70 MHz to 6 GHz), span or gain (0 to 70 dB)");
        }
        auto error = command(method, c);
        if (!error.isEmpty())
            return fail("rejected", error);
        sendReply(client, encode({{"result", status(state(), access)}}));
    }
} // namespace api
