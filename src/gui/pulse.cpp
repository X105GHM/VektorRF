#include "pages.h"
#include "device/radio.h"
#include "device/reference.h"
#include "protocols/pulses.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFile>
#include <QLabel>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <atomic>
#include <memory>
#include <thread>

namespace
{
    class Timeline final : public QWidget
    {
    public:
        std::vector<pulses::Pair> edges;

        void paintEvent(QPaintEvent*) override
        {
            QPainter p(this);
            p.fillRect(rect(), QColor("#101112"));
            int length = 0;
            for (auto v : edges)
                length += v.highUs + v.lowUs;
            if (length == 0)
            {
                p.setPen(Qt::white);
                p.drawText(rect(), Qt::AlignCenter, "Noch kein Pulszug");
                return;
            }
            int left = 50, w = width() - 80, base = height() - 46;
            p.setPen(Qt::lightGray);
            p.drawText(10, 36, "1");
            p.drawText(10, base, "0");
            for (int i = 0; i <= 10; i++)
            {
                int x = left + w * i / 10;
                p.setPen(QColor("#474b4d"));
                p.drawLine(x, 11, x, base + 8);
                p.setPen(Qt::lightGray);
                p.drawText(QRect(x - 30, base + 10, 60, 24), Qt::AlignCenter, QString::number(i * length / 10000., 'f', 2));
            }
            p.drawText(6, base + 27, "ms");
            double x = left;
            QPolygonF line;
            for (auto v : edges)
            {
                line << QPointF(x, base) << QPointF(x, 30);
                x += double(w) * v.highUs / length;
                line << QPointF(x, 30) << QPointF(x, base);
                x += double(w) * v.lowUs / length;
            }
            line << QPointF(x, base);
            p.setPen(QPen(QColor("#ffef12"), 1.4));
            p.drawPolyline(line);
        }
    };

    class PulsePage final : public MeasurementPage
    {
        pulses::Capture capture;
        std::atomic<int> stage = 0;
        std::atomic<double> threshold = 0;
        QString error;
        QTimer poll;
        std::jthread thread;

        void receive(std::stop_token stop, double hz, double gain, std::optional<double> level, QString path)
        {
            pulses::Detector detector(level);
            std::unique_ptr<Radio, decltype(&radio_close)> radio(nullptr, radio_close);
            QFile file(path);
            double rate = 2e6;
            auto check = [&](int rc)
            {
                if (rc < 0)
                    throw std::runtime_error(radio_error(radio.get()));
            };
            if (path.isEmpty())
            {
                requireImages();
                char msg[512] = {};
                radio.reset(radio_open(boardSerial(), 0, msg));
                if (!radio)
                    throw std::runtime_error(msg);
                check(radio_configure(radio.get(), 0, &rate, &gain, 16));
                if (std::abs(rate - 2e6) > 1)
                    throw std::runtime_error("2 MS/s nicht verfügbar");
                check(radio_tune(radio.get(), &hz));
                check(radio_start(radio.get(), 0));
            }
            else
            {
                if (!file.open(QIODevice::ReadOnly) || !file.size() || file.size() % sizeof(IQ))
                    throw std::runtime_error("CF32-Datei ungültig");
                if (path.contains("sps_") && !path.contains("_2000000sps_"))
                    throw std::runtime_error("Die Pulsanalyse erwartet 2 MS/s");
            }
            std::vector<IQ> iq(16384);
            double expected = -1;
            while (!stop.stop_requested())
            {
                int n;
                if (radio)
                {
                    double stamp = 0;
                    n = radio_read(radio.get(), iq.data(), iq.size(), &stamp);
                    check(n);
                    if (!n || (expected >= 0 && std::llround((stamp - expected) * rate) != 0))
                        throw std::runtime_error("RX-Lücke. Trigger erneut starten.");
                    expected = stamp + n / rate;
                }
                else
                {
                    if (file.atEnd())
                        throw std::runtime_error("Kein vollständiger Pulszug in der Datei");
                    auto bytes = file.read(reinterpret_cast<char*>(iq.data()), iq.size() * sizeof(IQ));
                    if (bytes <= 0 || bytes % sizeof(IQ))
                        throw std::runtime_error("CF32-Lesefehler");
                    n = int(bytes / sizeof(IQ));
                }
                if (detector.push(std::span(iq).first(n)))
                {
                    capture = detector.result();
                    return;
                }
                threshold = detector.result().threshold;
                stage = detector.triggered() ? 2 : detector.ready() ? 1 : 0;
            }
        }

    public:
        explicit PulsePage(QWidget* parent) : MeasurementPage(parent)
        {
            auto* layout = new QVBoxLayout(this);
            auto* controls = new QHBoxLayout;
            layout->addLayout(controls);
            auto spin = [&](double min, double max, int decimals, double value, QString unit)
            {
                auto* s = new QDoubleSpinBox;
                s->setDecimals(decimals);
                s->setRange(min, max);
                s->setValue(value);
                s->setSuffix(unit);
                controls->addWidget(s);
                return s;
            };
            controls->addWidget(new QLabel("RX0"));
            auto* center = spin(70, 6000, 6, 433.92, " MHz");
            auto* gain = spin(0, 70, 0, 28, " dB");
            auto* automatic = new QCheckBox("Auto-Schwelle");
            automatic->setChecked(true);
            controls->addWidget(automatic);
            auto* level = spin(-110, 0, 1, -45, " dBFS");
            level->setEnabled(false);
            connect(automatic, &QCheckBox::toggled, level, &QWidget::setDisabled);
            controls->addStretch();
            auto* open = new QPushButton("CF32 öffnen");
            auto* arm = new QPushButton("Trigger starten");
            arm->setObjectName("live");
            controls->addWidget(open);
            controls->addWidget(arm);
            auto* status = new QLabel("2 MS/s   /   OOK   ·   Trigger starten, auf BEREIT warten und die eigene "
                                      "Fernbedienung betätigen.");
            status->setTextFormat(Qt::PlainText);
            layout->addWidget(status);
            auto* band = new QLabel("1    Pulsfolge    /    8 µs pro Zeitstufe");
            band->setStyleSheet("background:#254f9c; padding:4px; font-weight:bold");
            layout->addWidget(band);
            auto* plot = new Timeline;
            plot->setMinimumHeight(150);
            layout->addWidget(plot, 2);
            auto* readout = new QHBoxLayout;
            layout->addLayout(readout);
            auto* list = new QComboBox;
            list->setSizeAdjustPolicy(QComboBox::AdjustToContents);
            auto* summary = new QLabel;
            summary->setStyleSheet("color:#66efff; font-weight:bold");
            readout->addWidget(list);
            readout->addWidget(summary, 1);
            auto* output = new QPlainTextEdit;
            output->setReadOnly(true);
            output->setStyleSheet("font:15px Consolas; background:#101112; padding:8px");
            layout->addWidget(output, 3);
            layout->addWidget(new QLabel("Kurz = 0    ·    Lang = 1    ·    PWM misst EIN, PPM misst AUS    ·    ? = mehrdeutig    ·    "
                                         "Hex zeigt vollständige Vierergruppen. Profiltreffer sind Hinweise."));
            auto select = [=, this](int i)
            {
                if (i < 0 || size_t(i) >= capture.packets.size())
                    return;
                const auto& packet = capture.packets[i];
                plot->edges = packet.edges;
                plot->update();
                summary->setText(
                    packet.coding + "    /    " + (packet.profile.isEmpty() ? "Kein Profiltreffer" : "Kandidat   " + packet.profile));
                QString text = QString("BITS  [%1]   %2\nHEX          %3\n\nPuls       EIN [µs]    AUS [µs]\n")
                                   .arg(packet.bits.size())
                                   .arg(packet.bits.isEmpty() ? "nicht erkannt" : packet.bits, packet.hex);
                int k = 0;
                for (auto e : packet.edges)
                    text += QString("%1 %2 %3\n").arg(++k, 4).arg(e.highUs, 12).arg(e.lowUs, 11);
                output->setPlainText(text);
            };
            connect(list, &QComboBox::currentIndexChanged, select);
            auto busy = [=](bool on)
            {
                arm->setText(on ? "Abbrechen" : "Trigger starten");
                for (QWidget* w : std::initializer_list<QWidget*>{center, gain, automatic, open})
                    w->setEnabled(!on);
                level->setEnabled(!on && !automatic->isChecked());
            };
            suspend = [=, this]
            {
                if (!thread.joinable())
                    return;
                thread.request_stop();
                thread.join();
                poll.stop();
                busy(false);
                status->setText("Trigger angehalten");
            };
            connect(&poll, &QTimer::timeout,
                [=, this]
                {
                    int step = stage;
                    if (step != 3)
                    {
                        status->setText(step == 0 ? "Empfänger einrichten und Rauschen messen …"
                                                  : QString("%1    /    Schwelle %2 dBFS    /    2 MS/s")
                                                        .arg(step == 1 ? "BEREIT" : "TRIGGER")
                                                        .arg(threshold.load(), 0, 'f', 1));
                        return;
                    }
                    thread.join();
                    poll.stop();
                    busy(false);
                    if (!error.isEmpty())
                    {
                        status->setText(error);
                        return;
                    }
                    status->setText(QString("Treffer   /   Spitze %1 dBFS    Schwelle %2 dBFS    %3")
                            .arg(capture.peak, 0, 'f', 1)
                            .arg(capture.threshold, 0, 'f', 1)
                            .arg(capture.limited ? "Aufnahmegrenze erreicht" : ""));
                    for (size_t i = 0; i < capture.packets.size(); i++)
                    {
                        auto& packet = capture.packets[i];
                        list->addItem(QString("Folge %1   /   %2 Pulse").arg(i + 1).arg(packet.edges.size()));
                    }
                });
            auto begin = [=, this](QString file)
            {
                if (thread.joinable())
                {
                    suspend();
                    return;
                }
                list->clear();
                output->clear();
                summary->clear();
                plot->edges.clear();
                plot->update();
                capture = {};
                error.clear();
                stage = 0;
                busy(true);
                auto setting = automatic->isChecked() ? std::optional<double>{} : level->value();
                thread = std::jthread(
                    [this, file, setting, f = center->value() * 1e6, g = gain->value()](std::stop_token stop)
                    {
                        try
                        {
                            receive(stop, f, g, setting, file);
                        }
                        catch (const std::exception& e)
                        {
                            error = QString::fromUtf8(e.what());
                        }
                        stage = 3;
                    });
                poll.start(80);
            };
            connect(arm, &QPushButton::clicked,
                [=]
                {
                    begin({});
                });
            connect(open, &QPushButton::clicked,
                [=, this]
                {
                    auto path = QFileDialog::getOpenFileName(this, "IQ-Aufnahme mit 2 MS/s", {}, "IQ (*.cf32)");
                    if (!path.isEmpty())
                        begin(path);
                });
        }
    };
} // namespace

MeasurementPage* makePulsePage(QWidget* parent)
{
    return new PulsePage(parent);
}
