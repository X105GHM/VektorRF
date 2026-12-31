#include "pages.h"
#include "usb.h"
#include "display.h"
#include <QComboBox>
#include <QCheckBox>
#include <QDateTime>
#include <QDialog>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QSaveFile>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

bool usbSettings(QWidget* parent, Worker& worker, SpectrumDisplay* display, const Settings& initial,
                 int& selectedProfile, int& selectedRate) {
    QDialog box(parent);
    box.setWindowTitle("USB und Abtastrate");
    box.resize(840, 570);
    auto* layout = new QVBoxLayout(&box);
    layout->setContentsMargins(20, 18, 20, 18);
    layout->setSpacing(12);
    auto* title = new QLabel(QString("IQ-Durchsatz    /    Kanal %1    ·    %2 MHz")
                                 .arg(initial.channel)
                                 .arg(initial.center / 1e6));
    title->setStyleSheet("font-size:18px;font-weight:600;color:#61ded8");
    layout->addWidget(title);
    auto* desc = new QLabel(
        "Der Test misst die USB-Rate für rohe IQ-Daten. Die Span-Automatik arbeitet unabhängig davon. "
        "Nach Port- oder Kabelwechsel erneut prüfen. 8 Bit reduziert Datenmenge und Amplitudenauflösung.");
    desc->setWordWrap(true);
    layout->addWidget(desc);
    auto* controls = new QHBoxLayout;
    layout->addLayout(controls);
    auto* profile = new QComboBox;
    profile->setObjectName("profile");
    for (auto p : rx::profiles)
        profile->addItem(p.name);
    profile->setCurrentIndex(selectedProfile);
    controls->addWidget(profile);
    auto* duration = new QComboBox;
    duration->setObjectName("duration");
    for (int seconds : {3, 10, 60})
        duration->addItem(QString("%1 s pro Stufe").arg(seconds), seconds);
    duration->setCurrentIndex(1);
    controls->addWidget(duration);
    auto* scope = new QComboBox;
    scope->setObjectName("scope");
    scope->addItems({"Alle Raten", "Nur gewählte Rate"});
    controls->addWidget(scope);
    auto* start = new QPushButton("Test starten");
    start->setObjectName("start");
    controls->addWidget(start);
    auto* verify =
        new QCheckBox("Beste Stufe für 60 s bestätigen. Bei Verlusten die nächste bestandene Rate prüfen.");
    verify->setChecked(true);
    layout->addWidget(verify);
    auto* table = new QTableWidget(0, 6);
    table->setHorizontalHeaderLabels(
        {"MS/s", "Dauer (s)", "IQ (MB/s)", "Überläufe", "Fehlende IQ", "Ergebnis"});
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->verticalHeader()->hide();
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->setStyleSheet("QHeaderView::section{background:#1b2b3c;color:#b9ccdf;padding:6px;border:0;}"
                         "QTableWidget{gridline-color:#243448;border:1px solid #29394b;}");
    layout->addWidget(table, 1);
    auto* message = new QLabel;
    message->setObjectName("message");
    message->setWordWrap(true);
    message->setMinimumHeight(44);
    layout->addWidget(message);
    auto* buttons = new QHBoxLayout;
    layout->addLayout(buttons);
    auto* csv = new QPushButton("CSV sichern");
    auto* rate = new QComboBox;
    rate->setObjectName("rate");
    for (auto msps : rx::rates)
        rate->addItem(rx::name(msps));
    rate->setCurrentIndex(selectedRate);
    auto* apply = new QPushButton("Übernehmen");
    apply->setObjectName("live");
    auto* close = new QPushButton("Schließen");
    buttons->addWidget(csv);
    buttons->addStretch();
    buttons->addWidget(new QLabel("Test-Rate"));
    buttons->addWidget(rate);
    buttons->addWidget(apply);
    buttons->addWidget(close);
    for (auto* b : {csv, start, apply, close})
        b->setAutoDefault(false);

    QTimer poll;
    QElapsedTimer watchdog;
    int index = 0, last = 0, best = -1;
    std::vector<int> candidates;
    bool confirming = false;
    QString report;
    auto clear = [&] {
        table->setRowCount(0);
        csv->setEnabled(false);
        message->setText("Rate manuell wählen oder die höchste verlustfreie Stufe ermitteln. "
                         "Ein längerer Test erhöht die Aussagekraft.");
    };
    clear();
    auto busy = [&](bool running) {
        for (auto* control : {profile, scope, rate, duration})
            control->setEnabled(!running);
        verify->setEnabled(!running && duration->currentData().toInt() < 60 && scope->currentIndex() == 0);
        apply->setEnabled(!running);
        csv->setEnabled(!running && table->rowCount() > 0);
        start->setText(running ? "Abbrechen" : "Test starten");
    };
    auto stop = [&] {
        poll.stop();
        Settings idle;
        idle.running = false;
        worker.apply(idle);
        busy(false);
    };
    auto next = [&] {
        Settings s = initial;
        s.running = true;
        s.usbTest = true;
        s.size = 0;
        s.targetRbw = 0;
        s.analysis = {};
        s.sweep = false;
        s.span = 0;
        s.audioMode = audio::Mode::Off;
        s.capture.clear();
        s.analysis.trigger = false;
        auto p = rx::profiles[profile->currentIndex()];
        s.bits = p.bits;
        s.frameBytes = p.bytes;
        s.rate = rx::rates[index] * 1e6;
        display->clearTrace();
        worker.apply(s);
        watchdog.restart();
        message->setText("Verbindung wird eingerichtet …  " + rx::name(rx::rates[index]));
    };
    QObject::connect(profile, &QComboBox::currentIndexChanged, clear);
    auto optionsChanged = [&] {
        clear();
        busy(false);
    };
    QObject::connect(duration, &QComboBox::currentIndexChanged, optionsChanged);
    QObject::connect(scope, &QComboBox::currentIndexChanged, optionsChanged);
    QObject::connect(verify, &QCheckBox::toggled, clear);
    QObject::connect(start, &QPushButton::clicked, [&] {
        if (poll.isActive()) {
            stop();
            message->setText("Test abgebrochen. Keine automatische Änderung.");
            return;
        }
        best = -1;
        candidates.clear();
        confirming = false;
        index = scope->currentIndex() ? rate->currentIndex() : 0;
        last = scope->currentIndex() ? index : int(rx::rates.size()) - 1;
        report = "utc,channel,center_hz,gain_db,bits,frame_bytes,requested_msps,actual_msps,"
                 "target_s,elapsed_s,processed_iq,iq_MB_s,overruns,missing,clock_errors,result\n";
        clear();
        busy(true);
        next();
        poll.start(25);
    });
    QObject::connect(&poll, &QTimer::timeout, [&] {
        Frame f;
        const int seconds = confirming ? 60 : duration->currentData().toInt();
        if (!worker.take(f)) {
            if (watchdog.elapsed() > 30000) {
                stop();
                message->setText("Keine RX-Daten. Anschluss prüfen und Test neu starten.");
            }
            return;
        }
        watchdog.restart();

        const double target = rx::rates[index] * 1e6;
        const double mb = f.elapsed > 0 ? f.processed / f.elapsed * f.settings.bits / 4e6 : 0;
        message->setText(QString("Prüfe %1 MS/s   ·   %2 / %3 s   ·   %4 MB/s   ·   %5")
                             .arg(target / 1e6)
                             .arg(f.elapsed, 0, 'f', 1)
                             .arg(seconds)
                             .arg(mb, 0, 'f', 1)
                             .arg(confirming ? "Bestätigung"
                                             : QString("%1 von %2")
                                                   .arg(table->rowCount() + 1)
                                                   .arg(scope->currentIndex() ? 1 : last + 1)));
        if (!f.failed && !f.overflows && !f.missing && !f.clockErrors && f.elapsed < seconds)
            return;
        bool pass = rx::clean(f, target, seconds);
        if (pass) {
            best = index;
            if (!confirming)
                candidates.push_back(index);
        }
        QString result = pass                         ? "OK"
                         : f.failed                   ? "Fehler"
                         : f.clockErrors              ? "Zeitfehler"
                         : (f.missing || f.overflows) ? "Verlust"
                                                      : "Zu langsam";
        QStringList values{QString::number(target / 1e6), QString::number(f.elapsed, 'f', 2),
                           QString::number(mb, 'f', 1),   QString::number(f.overflows),
                           QString::number(f.missing),    result};
        int row = table->rowCount();
        table->insertRow(row);
        for (int col = 0; col < values.size(); ++col) {
            auto* item = new QTableWidgetItem(values[col]);
            item->setTextAlignment(Qt::AlignCenter);
            if (col == 5)
                item->setForeground(QColor(pass ? "#61ded8" : "#ffaf72"));
            if (f.failed)
                item->setToolTip(f.message);
            table->setItem(row, col, item);
        }
        table->scrollToBottom();
        report += QStringList{QDateTime::currentDateTimeUtc().toString(Qt::ISODate),
                              QString::number(initial.channel),
                              QString::number(initial.center, 'f', 0),
                              QString::number(initial.gain),
                              QString::number(f.settings.bits),
                              QString::number(f.settings.frameBytes),
                              values[0],
                              f.failed ? "" : QString::number(f.settings.rate / 1e6),
                              QString::number(seconds),
                              values[1],
                              QString::number(f.processed),
                              values[2],
                              values[3],
                              values[4],
                              QString::number(f.clockErrors),
                              result}
                      .join(',') +
                  "\n";
        if (f.failed && f.elapsed == 0 && (!row || f.message.contains("nicht gefunden"))) {
            stop();
            message->setText(f.message);
            return;
        }
        if (!confirming && ++index <= last) {
            next();
            return;
        }
        if (!confirming && !scope->currentIndex() && verify->isChecked() && seconds < 60 && best >= 0) {
            confirming = true;
            best = -1;
        }
        if (confirming && best < 0 && !candidates.empty()) {
            index = candidates.back();
            candidates.pop_back();
            next();
            return;
        }
        stop();
        if (best < 0)
            message->setText("Keine verlustfreie Stufe. Die vorherige Rate bleibt ausgewählt.");
        else {
            rate->setCurrentIndex(best);
            for (int i = table->rowCount() - 1; i >= 0; --i) {
                if (table->item(i, 0)->text() == QString::number(rx::rates[best])) {
                    table->scrollToItem(table->item(i, 0), QAbstractItemView::PositionAtCenter);
                    break;
                }
            }
            message->setText(QString("Höchste bestandene Stufe im %1-s-Test   ·   %2. "
                                     "„Übernehmen“ speichert das Testprofil. Der Span bleibt unverändert.")
                                 .arg(seconds)
                                 .arg(rate->currentText()));
        }
    });
    QObject::connect(csv, &QPushButton::clicked, [&] {
        auto name = QFileDialog::getSaveFileName(
            &box, "Testergebnis sichern",
            "VectorRF-" + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss") + ".csv", "CSV (*.csv)");
        if (name.isEmpty())
            return;
        QSaveFile out(name);
        const auto data = report.toUtf8();
        if (!out.open(QIODevice::WriteOnly) || out.write(data) != data.size() || !out.commit())
            message->setText(out.errorString());
        else
            message->setText("Gesichert  ·  " + name);
    });
    QObject::connect(apply, &QPushButton::clicked, &box, &QDialog::accept);
    QObject::connect(close, &QPushButton::clicked, &box, &QDialog::reject);
    const bool accepted = toolPage(box, "USB-Test") == QDialog::Accepted;
    stop();
    if (accepted) {
        selectedProfile = profile->currentIndex();
        selectedRate = rate->currentIndex();
    }
    return accepted;
}
