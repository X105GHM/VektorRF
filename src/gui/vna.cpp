#include "pages.h"
#include "vna.h"
#include "vna/receiver.h"
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QSlider>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <atomic>
#include <thread>

using namespace vna;

namespace
{
    const QStringList ports = {"S21", "S12", "S11", "S22"};
    const QStringList views = {"Betrag · dB", "Betrag · linear", "Phase", "Phase entfaltet", "Gruppenlaufzeit", "Smith · 50 Ω", "Polar",
        "Realteil", "Imaginärteil", "VSWR", "Rückflussdämpfung", "Einfügedämpfung", "Impedanz · Ω"};

    QString decimal(double v)
    {
        return std::isfinite(v) ? QString::number(v, 'g', 14) : QString{};
    }

    int countValid(const SweepData& data)
    {
        return int(std::count_if(data.begin(), data.end(),
            [](auto& m)
            {
                return m.valid;
            }));
    }

    QByteArray touchstone(const Config& cfg, const Book& book, Extension first, Extension second)
    {
        if (!book.ready(S21, Solt))
            return {};
        std::array<Curve, 4> curves;
        for (auto p : {S11, S21, S12, S22})
            curves[p] = calculate(cfg, book, p, Solt, first, second);
        QString text = QString("! VectorRF %1 / SOLT / ideal standards / isolation assumed zero\n"
                               "! P1 %2 ns %3 dB / P2 %4 ns %5 dB\n# Hz S RI R 50\n")
                           .arg(cfg.simulation ? "SIMULATION" : "DUAL RX")
                           .arg(first.ns)
                           .arg(first.lossDb)
                           .arg(second.ns)
                           .arg(second.lossDb);
        for (int i = 0; i < cfg.points; ++i)
        {
            text += decimal(cfg.hz(i));
            for (auto p : {S11, S21, S12, S22})
            {
                const auto& pt = curves[p][i];
                if (!pt.valid)
                    return {};
                text += " " + decimal(pt.s.real()) + " " + decimal(pt.s.imag());
            }
            text += "\n";
        }
        return text.toUtf8();
    }

    QByteArray csv(
        const Config& cfg, Port port, Correction correction, const Curve& curve, const SweepData& raw, Extension first, Extension second)
    {
        QString text = "source,port,correction,frequency_hz,valid,real,imag,db,phase_deg,unwrapped_deg,delay_ns,"
                       "reference_dbfs,coherence,rx_gain_db,averages,p1_ns,p1_db,p2_ns,p2_db\n";
        const QStringList names = {"raw", "local", "solt"};
        for (size_t i = 0; i < curve.size(); ++i)
        {
            const auto& p = curve[i];
            text += QStringList{cfg.simulation ? "SIM" : "DUAL_RX", ports[port], names[correction], decimal(p.hz), p.valid ? "1" : "0",
                        decimal(p.scalar(Real)), decimal(p.scalar(Imag)), decimal(p.scalar(Log)), decimal(p.scalar(Phase)),
                        decimal(p.scalar(Unwrapped)), decimal(p.scalar(Delay)), decimal(raw[i].refDb), decimal(raw[i].coherence),
                        cfg.simulation ? "" : decimal(cfg.gain), decimal(cfg.averages), decimal(first.ns), decimal(first.lossDb),
                        decimal(second.ns), decimal(second.lossDb)}
                        .join(',') +
                    "\n";
        }
        return text.toUtf8();
    }
} // namespace

class VnaPage final : public MeasurementPage
{
    Config cfg;
    Receiver radio;
    Book book;
    std::jthread thread;
    std::atomic<bool> complete = false;
    SweepData received;
    QString error;
    Port requested = S21;
    Standard standard = Dut;
    QTimer poll;

public:
    VnaPage(QWidget* parent, bool simulation, bool preview);

    ~VnaPage() override
    {
        if (thread.joinable())
            thread.join();
    }
};

VnaPage::VnaPage(QWidget* parent, bool simulation, bool preview) : MeasurementPage(parent)
{

    this->setWindowTitle("VectorRF    /    Vector Network Analyzer");
    this->setMinimumSize(1080, 710);
    this->resize(1330, 810);
    this->setStyleSheet(R"(
        QTabWidget::pane {border:0;}
        QTabBar::tab {padding:8px;}
        QSpinBox,QDoubleSpinBox {background:#1b2b3c;border:1px solid #34485c;border-radius:4px;padding:4px;}
        #sidebar, #sidebar QLabel, #page {background:#121e2c;}
        #sidebar QPushButton {padding:0 6px;}
    )");
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 14, 16, 12);
    layout->setSpacing(10);
    auto label = [](QString text, QString style = {})
    {
        auto* l = new QLabel(text);
        l->setStyleSheet(style);
        return l;
    };
    auto button = [](QString text)
    {
        auto* b = new QPushButton(text);
        b->setAutoDefault(false);
        return b;
    };
    auto combo = [](QStringList options, int pos = 0)
    {
        auto* b = new QComboBox;
        b->addItems(options);
        b->setCurrentIndex(pos);
        return b;
    };
    auto* bar = new QHBoxLayout;
    layout->addLayout(bar);
    bar->addWidget(label("VectorRF", "font-size:22px;font-weight:700;color:white"));
    bar->addSpacing(14);
    bar->addWidget(label("Vector Network Analyzer", "color:#afc3d6;font-size:16px"));
    bar->addStretch();
    auto* state = label("");
    bar->addWidget(state);
    bar->addSpacing(14);
    bar->addWidget(label("TX AUS   ·   gesperrt", "font-weight:600;color:#9eb5cb"));
    bar->addSpacing(10);
    auto* source = combo({"B220 Mini · 2 RX"});
    #ifdef VECTORRF_TEST
        source->addItem("Simulation");
        source->setCurrentIndex(int(simulation));
    #else
        source->setEnabled(false);
    #endif
    bar->addWidget(source);
    auto* exit = button(parent ? "Zurück zum Spektrum" : "Schließen");
    if (parent)
        exit->hide();
    bar->addWidget(exit);
    auto* body = new QHBoxLayout;
    layout->addLayout(body, 1);
    auto* left = new QVBoxLayout;
    body->addLayout(left, 1);
    auto* selectors = new QHBoxLayout;
    left->addLayout(selectors);
    auto* port = combo(ports);
    auto* view = combo({});
    auto* correction = combo({"Rohverhältnis", "Through / OSL", "SOLT · Zweitor"}, 1);
    auto* exportData = button("CSV");
    exportData->setToolTip("Aktuellen Pfad als CSV sichern");
    auto* twoPort = button("Touchstone");
    twoPort->setToolTip("Vollständigen SOLT-Datensatz als .s2p sichern");
    selectors->addWidget(port);
    selectors->addWidget(view);
    selectors->addWidget(correction);
    selectors->addStretch();
    selectors->addWidget(exportData);
    selectors->addWidget(twoPort);
    auto* plot = new VnaPlot;
    left->addWidget(plot, 1);
    auto* readout = label("", "color:#80e6ed;background:#102433;padding:10px;font-weight:600");
    readout->setMinimumWidth(1);
    readout->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    left->addWidget(readout);
    auto* marker = new QSlider(Qt::Horizontal);
    left->addWidget(marker);
    auto* side = new QWidget;
    side->setObjectName("sidebar");
    side->setFixedWidth(326);
    body->addWidget(side);
    auto* panel = new QVBoxLayout(side);
    panel->setContentsMargins(14, 12, 14, 12);
    auto* tabs = new QTabWidget;
    panel->addWidget(tabs, 1);
    auto page = [=, this](QString title)
    {
        auto* w = new QWidget;
        w->setObjectName("page");
        tabs->addTab(w, title);
        auto* group = new QVBoxLayout(w);
        group->setContentsMargins(2, 12, 2, 6);
        group->setSpacing(10);
        return group;
    };
    auto hint = [=, this](QVBoxLayout* page, QString text)
    {
        auto* item = label(text, "color:#a6bfd3;font-size:13px");
        item->setWordWrap(true);
        page->addWidget(item);
        return item;
    };
    auto spin = [](double min, double max, double value, QString unit, int decimals)
    {
        auto* s = new QDoubleSpinBox;
        s->setDecimals(decimals);
        s->setRange(min, max);
        s->setValue(value);
        s->setSuffix(" " + unit);
        s->setKeyboardTracking(false);
        s->setMinimumHeight(33);
        return s;
    };
    auto* measurePage = page("Messung");
    auto* form = new QFormLayout;
    form->setSpacing(10);
    auto* center = spin(95, 5975, 2437, "MHz", 6);
    auto* gain = spin(0, 60, 10, "dB", 0);
    auto* points = combo({"65", "129", "257", "513"}, 2);
    auto* averages = combo({"8", "16", "32", "64", "128"}, 1);
    form->addRow("Mitte", center);
    form->addRow("Punkte", points);
    form->addRow("Mittelungen", averages);
    form->addRow("RX Gain", gain);
    measurePage->addLayout(form);
    auto* grid = hint(measurePage, "");
    auto* setup = hint(measurePage, "");
    #ifdef VECTORRF_TEST
        auto* demo = button("Simuliertes Zweitor laden");
        measurePage->addWidget(demo);
    #endif
    measurePage->addStretch();
    auto* standards = page("Abgleich");
    auto* steps = hint(standards, "");
    auto* thru = button("Through erfassen");
    auto* open = button("Open erfassen");
    auto* shorted = button("Short erfassen");
    auto* load = button("Load erfassen");
    auto* reset = button("Abgleich und Messungen löschen");
    for (auto* b : {thru, open, shorted, load, reset})
        standards->addWidget(b);
    hint(standards, "Nur ideale 50-Ω-Standards. Für SOLT alle vier Through-Pfade und beide OSL-Sätze erfassen.");
    standards->addStretch();
    auto* extension = page("Ebenen");
    auto* planes = new QFormLayout;
    auto* ns1 = spin(-5000, 5000, 0, "ns", 3);
    auto* ns2 = spin(-5000, 5000, 0, "ns", 3);
    auto* db1 = spin(0, 60, 0, "dB", 2);
    auto* db2 = spin(0, 60, 0, "dB", 2);
    planes->addRow("Laufzeit 1", ns1);
    planes->addRow("Verlust 1", db1);
    planes->addRow("Laufzeit 2", ns2);
    planes->addRow("Verlust 2", db2);
    extension->addLayout(planes);
    hint(extension, "Einfache Kabellaufzeit und Einfügedämpfung je Port. Reflexionen durchlaufen den Weg "
                    "zweimal. Nur Restwege nach dem Abgleich eintragen.");
    extension->addStretch();
    auto* progress = label("", "font-size:13px;color:#99b6ca");
    panel->addWidget(progress);
    auto* measure = button("Prüfling messen");
    measure->setObjectName("live");
    measure->setMinimumHeight(42);
    panel->addWidget(measure);
    auto* status = label("", "padding:9px 12px;color:#a6bfd3;background:#111e2c;");
    status->setMinimumWidth(1);
    status->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    layout->addWidget(status);
    auto current = [=, this]
    {
        return Port(port->currentIndex());
    };
    auto method = [=, this]
    {
        return Correction(correction->currentIndex());
    };
    auto first = [=, this]
    {
        return Extension{ns1->value(), db1->value()};
    };
    auto second = [=, this]
    {
        return Extension{ns2->value(), db2->value()};
    };
    auto updateMarker = [=, this]
    {
        plot->index = marker->value();
        plot->update();
        if (plot->curve.empty())
        {
            readout->setText("M1    —");
            return;
        }
        auto& m = plot->curve[plot->index];
        auto& raw = book.data[current()][Dut][plot->index];
        auto hz = QString::number(m.hz / 1e6, 'f', 6);
        QString data = m.valid ? QString("%1 dB     %2°").arg(m.scalar(Log), 0, 'f', 3).arg(m.scalar(Phase), 0, 'f', 2) : "Ungültig";
        readout->setText(QString("M1    %1 MHz      |      %2   %3      |      RX0   %4 dBFS      |      γ²   %5")
                .arg(hz, ports[current()], data)
                .arg(raw.refDb, 0, 'f', 1)
                .arg(raw.coherence, 0, 'f', 3));
    };
    auto refresh = [=, this]
    {
        auto q = current();
        bool reflection = q >= S11;
        for (auto* b : {open, shorted, load})
            b->setEnabled(reflection);
        auto& row = book.data[q];
        auto available = [=, this](Standard st) -> QString
        {
            if (row[st].empty())
                return "—";
            int n = countValid(row[st]);
            return n == cfg.points ? "✓" : QString("%1/%2").arg(n).arg(cfg.points);
        };
        progress->setText(QString("%1    DUT %2    Thru %3\n%4")
                .arg(ports[q], available(Dut), available(Through))
                .arg(reflection ? QString("Open %1    Short %2    Load %3").arg(available(Open), available(Short), available(Load))
                                : "Durchgangsabgleich pro Richtung"));
        steps->setText(reflection ? "Messbrücke am angeregten Port. Nacheinander Open, Short und Load anschließen. "
                                    "Für SOLT zusätzlich die Reflexion bei verbundenen Ports messen."
                                  : "Beide Ports direkt verbinden und Through erfassen. Anschließend den Prüfling "
                                    "einsetzen und messen.");
        QString direction = (q == S21 || q == S11) ? "Port 1" : "Port 2";
        QString destination = (q == S21 || q == S22) ? "Port 2" : "Port 1";
        setup->setText(cfg.simulation ? "Virtuelle Mehrtonquelle und synchroner Zweikanalempfang. Das Modell enthält systematische "
                                        "Messfehler."
                                      : QString("Externe Breitbandquelle an %1. RX0 misst die Referenz, RX1 %2 an %3. Signalweg "
                                                "extern umschalten. Keine Antennenmessung.")
                                            .arg(direction, reflection ? "die Reflexion" : "den Durchgang", destination));
        plot->view = View(view->currentData().toInt());
        plot->curve.clear();
        plot->notice.clear();
        int valid = 0;
        if (!book.ready(q, method()))
        {
            plot->notice = method() == Solt   ? "Für SOLT fehlen Standards oder Prüflingsmessungen.\nBenötigt werden OSL an "
                                                "beiden Ports sowie Through und DUT für alle vier Pfade."
                           : row[Dut].empty() ? "Noch keine Messung für " + ports[q] +
                                                    ".\nUnter Abgleich die Standards aufnehmen, dann den Prüfling messen."
                                              : "Abgleich fehlt. Standards erfassen oder Rohverhältnis anzeigen.";
        }
        else
        {
            plot->curve = calculate(cfg, book, q, method(), first(), second());
            valid = int(std::count_if(plot->curve.begin(), plot->curve.end(),
                [](auto& p)
                {
                    return p.valid;
                }));
            if (!valid)
                plot->notice = "Kein gültiger Messpunkt.\nReferenzpegel, Kohärenz und Kalibrierung prüfen.";
        }
        exportData->setEnabled(valid > 0);
        twoPort->setEnabled(method() == Solt && valid == cfg.points && !touchstone(cfg, book, first(), second()).isEmpty());
        marker->setEnabled(!plot->curve.empty());
        auto sourceText = cfg.simulation ? "SIMULATION" : "DUAL RX";
        status->setText(QString("%1    ·    %2    ·    %3 / %4 gültig    ·    Referenz ≥ −70 dBFS    ·    γ² "
                                "≥ 0,80    ·    Z₀ 50 Ω")
                .arg(sourceText, correction->currentText())
                .arg(valid)
                .arg(cfg.points));
        updateMarker();
    };
    auto chooseView = [=, this]
    {
        int old = view->currentData().toInt();
        QSignalBlocker block(view);
        view->clear();
        for (int i = 0; i < views.size(); ++i)
        {
            if ((i == Smith || i == Impedance || i == Vswr || i == ReturnLoss) && current() < S11)
                continue;
            if (i == InsertionLoss && current() >= S11)
                continue;
            view->addItem(views[i], i);
        }
        view->setCurrentIndex(std::max(0, view->findData(old)));
        refresh();
    };
    auto configure = [=, this]
    {
        cfg.simulation = source->currentIndex() == 1;
        QSignalBlocker block(center);
        center->setRange(cfg.simulation ? 95 : 71, cfg.simulation ? 5975 : 5999);
        cfg.center = center->value() * 1e6;
        cfg.points = points->currentText().toInt();
        cfg.averages = averages->currentText().toInt();
        cfg.gain = int(gain->value());
        radio.close();
        book = {};
        QSignalBlocker markerBlock(marker);
        marker->setRange(0, cfg.points - 1);
        marker->setValue(cfg.points / 2);
        gain->setEnabled(!cfg.simulation);
        #ifdef VECTORRF_TEST
            demo->setVisible(cfg.simulation);
        #endif
        state->setText(cfg.simulation ? "SIMULATION" : "EXTERNE QUELLE   ·   RX");
        state->setStyleSheet(cfg.simulation ? "color:#ffc45a;font-weight:600" : "color:#61ded8;font-weight:600");
        grid->setText(QString("%1 – %2 MHz\nAbstand %3 kHz   ·   Span %4 MHz")
                .arg(cfg.hz(0) / 1e6, 0, 'f', 4)
                .arg(cfg.hz(cfg.points - 1) / 1e6, 0, 'f', 4)
                .arg(cfg.step() / 1e3, 0, 'f', 3)
                .arg(cfg.rate() / 4e6));
        refresh();
    };
    #ifdef VECTORRF_TEST
        auto loadDemo = [=, this]
        {
            if (!cfg.simulation)
                return;
            try
            {
                Book next;
                for (auto q : {S21, S12, S11, S22})
                    for (auto st : {Open, Short, Load, Through, Dut})
                        if (q >= S11 || st <= Through)
                            next.data[q][st] = simulate(cfg, q, st);
                book = std::move(next);
                correction->setCurrentIndex(Solt);
                refresh();
            }
            catch (const std::exception& e)
            {
                status->setText(QString::fromUtf8(e.what()));
            }
        };

    #endif
    auto busy = [=, this](bool on)
    {
        source->setEnabled(!on);
        side->setEnabled(!on);
        port->setEnabled(!on);
        correction->setEnabled(!on);
        view->setEnabled(!on);
        exportData->setEnabled(!on && !plot->curve.empty() && plot->notice.isEmpty());
        if (on)
            twoPort->setEnabled(false);
    };
    auto acquire = [=, this](Standard target)
    {
        if (poll.isActive())
            return;
        requested = current();
        standard = target;
        busy(true);
        received.clear();
        error.clear();
        complete = false;
        status->setText(cfg.simulation ? "Simulation läuft …" : "Empfange RX0 und RX1   ·   TX gesperrt …");
        thread = std::jthread(
            [this, settings = cfg, requested = requested, standard = standard]
            {
                try
                {
                    #ifdef VECTORRF_TEST
                        if (settings.simulation)
                            received = simulate(settings, requested, standard);
                        else
                    #endif
                        received = radio.read(settings);
                }
                catch (const std::exception& e)
                {
                    error = QString::fromUtf8(e.what());
                }
                complete = true;
            });
        poll.start(20);
    };
    QObject::connect(&poll, &QTimer::timeout,
        [=, this]
        {
            if (!complete)
                return;
            thread.join();
            poll.stop();
            busy(false);
            if (!error.isEmpty())
            {
                book = {};
                radio.close();
                refresh();
                status->setText(error + "   ·   Messungen und Abgleich zurückgesetzt");
                return;
            }
            int count = countValid(received);
            book.data[requested][standard] = std::move(received);
            refresh();
            status->setText(QString("%1   ·   %2 / %3 gültige Rohwerte   ·   %4")
                    .arg(QStringList{"Prüfling", "Through", "Open", "Short", "Load"}[standard])
                    .arg(count)
                    .arg(cfg.points)
                    .arg(count ? "RX0 Referenz   ·   RX1 Messzweig" : "Referenzpegel und Kohärenz prüfen"));
        });

    QObject::connect(port, &QComboBox::currentIndexChanged, chooseView);
    QObject::connect(correction, &QComboBox::currentIndexChanged, refresh);
    QObject::connect(view, &QComboBox::currentIndexChanged, refresh);
    for (auto* c : {points, averages})
        QObject::connect(c, &QComboBox::currentIndexChanged, configure);
    QObject::connect(source, &QComboBox::currentIndexChanged,
        [=, this]
        {
            configure();
            for (auto* s : {ns1, ns2, db1, db2})
                s->setValue(0);
            #ifdef VECTORRF_TEST
                if (cfg.simulation)
                {
                    loadDemo();
                    return;
                }
            #endif
            correction->setCurrentIndex(Local);
        });
    for (auto* s : {center, gain})
        QObject::connect(s, &QDoubleSpinBox::valueChanged, configure);
    for (auto* s : {ns1, ns2, db1, db2})
        QObject::connect(s, &QDoubleSpinBox::valueChanged, refresh);
    QObject::connect(marker, &QSlider::valueChanged, updateMarker);
    plot->select = [=, this](int i)
    {
        marker->setValue(i);
    };
    QObject::connect(reset, &QPushButton::clicked, configure);
    #ifdef VECTORRF_TEST
        QObject::connect(demo, &QPushButton::clicked, loadDemo);
    #endif
    QObject::connect(thru, &QPushButton::clicked,
        [=, this]
        {
            acquire(Through);
        });
    QObject::connect(open, &QPushButton::clicked,
        [=, this]
        {
            acquire(Open);
        });
    QObject::connect(shorted, &QPushButton::clicked,
        [=, this]
        {
            acquire(Short);
        });
    QObject::connect(load, &QPushButton::clicked,
        [=, this]
        {
            acquire(Load);
        });
    QObject::connect(measure, &QPushButton::clicked,
        [=, this]
        {
            acquire(Dut);
        });
    QObject::connect(exit, &QPushButton::clicked, this,
        [this]
        {
            reject();
        });
    auto save = [=, this](bool both)
    {
        auto bytes = both ? touchstone(cfg, book, first(), second())
                          : csv(cfg, current(), method(), plot->curve, book.data[current()][Dut], first(), second());
        if (bytes.isEmpty())
            return;
        QString name =
            QString("%1_%2_%3Hz").arg(cfg.simulation ? "SIM" : "DUAL_RX", both ? "SOLT" : ports[current()]).arg(cfg.center, 0, 'f', 0) +
            (both ? ".s2p" : ".csv");
        auto file = QFileDialog::getSaveFileName(this, "Komplexe Messwerte sichern", name, both ? "Touchstone (*.s2p)" : "CSV (*.csv)");
        if (file.isEmpty())
            return;
        QSaveFile out(file);
        if (!out.open(QIODevice::WriteOnly) || out.write(bytes) != bytes.size() || !out.commit())
            QMessageBox::warning(this, "Export", out.errorString());
    };
    QObject::connect(exportData, &QPushButton::clicked,
        [=, this]
        {
            save(false);
        });
    QObject::connect(twoPort, &QPushButton::clicked,
        [=, this]
        {
            save(true);
        });
    configure();
    chooseView();
    #ifdef VECTORRF_TEST
        if (simulation)
            loadDemo();
        if (preview)
        {
            this->setAttribute(Qt::WA_DontShowOnScreen);
            QTimer::singleShot(100, this,
                [=, this]
                {
                    auto path = QCoreApplication::applicationDirPath();
                    bool ok = simulation && exportData->isEnabled() && this->grab().save(path + "/vna.png");
                    port->setCurrentIndex(S11);
                    view->setCurrentIndex(view->findData(Smith));
                    tabs->setCurrentIndex(1);
                    ok = ok && plot->view == Smith && plot->curve.size() == size_t(cfg.points) && this->grab().save(path + "/smith.png");
                    for (auto q : {S21, S12, S11, S22})
                    {
                        port->setCurrentIndex(q);
                        for (int i = 0; i < view->count(); ++i)
                        {
                            view->setCurrentIndex(i);
                            ok = ok && !plot->grab().isNull();
                        }
                    }
                    ok = ok &&
                         csv(cfg, current(), method(), plot->curve, book.data[current()][Dut], first(), second()).count('\n') == cfg.points + 1;
                    auto lines = touchstone(cfg, book, first(), second()).split('\n');
                    ok = ok && twoPort->isEnabled() && lines.size() == cfg.points + 4 && lines[2] == "# Hz S RI R 50";
                    if (ok)
                    {
                        auto fields = lines[3].split(' ');
                        auto expected = model(cfg.hz(0), cfg.center);
                        int k = 1;
                        for (auto q : {S11, S21, S12, S22})
                        {
                            ok = ok && fields.size() == 9 && std::abs(C(fields[k].toDouble(), fields[k + 1].toDouble()) - expected[q]) < 2e-5;
                            k += 2;
                        }
                        book.data[S12][Through][0].valid = false;
                        refresh();
                        ok = ok && !twoPort->isEnabled();
                    }
                    center->setValue(915);
                    ok = ok && plot->curve.empty() && !exportData->isEnabled();
                    this->done(ok ? 0 : 1);
                });
        }
    #endif
    suspend = [=, this]
    {
        poll.stop();
        if (thread.joinable())
            thread.join();
        busy(false);
        if (!cfg.simulation)
        {
            radio.close();
            book = {};
            refresh();
            status->setText("RX freigegeben. Messdaten und Abgleich gelten nur innerhalb einer Gerätesitzung.");
        }
    };
}

MeasurementPage* makeVnaPage(QWidget* parent)
{
    return new VnaPage(parent, false, false);
}

int networkAnalyzer(QWidget* parent, bool simulation, bool preview)
{
    VnaPage page(parent, simulation, preview);
    int result = page.exec();
    return preview ? result : 0;
}
