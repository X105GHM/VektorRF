#pragma once
#include "spectrum/worker.h"
#include <QJsonObject>
#include <QLocalServer>
#include <QLockFile>
#include <QSet>
#include <QThreadPool>
#include <functional>

namespace api
{
    enum class Access
    {
        Off,
        Read,
        Control
    };

    struct State
    {
        const Settings& settings;
        const Frame* frame;
        qint64 runId, frameId, receivedMs;
        double markerHz;
        bool active, recording, busy;
        QString error;
    };

    struct Change
    {
        double center, span;
        int gain;
        Window window;
        int points; // -1 preserves the current RBW/points selection, 0 selects Auto
        sa::Detector detector;
        sa::Mode trace;
        sa::Flatness flatness;
    };

    // All device changes are dispatched on the UI thread through the normal controls.
    // Only immutable copies of requested traces cross into the serialization pool.
    class LocalApi final : public QObject
    {
    public:
        explicit LocalApi(QString name);
        ~LocalApi() override;
        QString setAccess(Access mode);
        std::function<State()> state;
        std::function<QString(const QString&, const Change&)> command;

    private:
        void accept();
        void request(QLocalSocket* client, const QByteArray& line);
        QString name;
        Access access = Access::Off;
        QLocalServer server;
        QLockFile lock;
        QThreadPool pool;
        int pending = 0;
        QSet<QLocalSocket*> clients;
    };
} // namespace api
