#include "pages.h"
#include "protocol.h"
#include "protocols/stream.h"
#include "protocols/schema.h"
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QFileDialog>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableView>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <memory>

namespace
{
    using namespace protocol;
    const auto cyan = QColor("#58dbe3"), muted = QColor("#93abc2");
    const QByteArray defaults = R"([
  {"name":"Temperatur", "type":"int16_t", "offset":0, "scale":0.01, "unit":"°C"},
  {"name":"Spannung", "type":"uint16_t", "offset":2, "unit":"mV"},
  {"name":"Aktiv", "type":"bool", "offset":4}
])";

    class Table : public QAbstractTableModel
    {
    public:
        Frames rows;
        QStringList names{"Zeit / s", "Kanal", "Typ", "Sender", "Empfänger", "Seq", "Byte", "Mbit/s", "Pegel", "FCS", "Details"};

        int rowCount(const QModelIndex& = {}) const override
        {
            return int(rows.size());
        }

        int columnCount(const QModelIndex& = {}) const override
        {
            return int(names.size());
        }

        QVariant headerData(int i, Qt::Orientation dir, int role) const override
        {
            if (role == Qt::DisplayRole && dir == Qt::Horizontal)
                return names[i];
            return {};
        }

        QVariant data(const QModelIndex& idx, int role) const override
        {
            const auto& f = rows[idx.row()];
            if (role == Qt::ForegroundRole)
            {
                if (f.fcs == Fcs::Bad)
                    return QColor("#ff9279");
                if (idx.column() == 2)
                    return f.kind == "ESP-NOW" ? cyan : QColor("#f3c171");
            }
            if (role != Qt::DisplayRole && role != Qt::ToolTipRole)
                return {};
            switch (idx.column())
            {
                case 0:
                    return QString::number(f.rx.seconds, 'f', 6);
                case 1:
                    return f.rx.channel ? QString::number(f.rx.channel) : "–";
                case 2:
                    return f.kind;
                case 3:
                    return f.source;
                case 4:
                    return f.destination;
                case 5:
                    return f.sequence;
                case 6:
                    return f.bytes;
                case 7:
                    return f.rx.mbps ? QString::number(f.rx.mbps) : "–";
                case 8:
                    return std::isfinite(f.rx.level) ? QString::number(f.rx.level, 'f', 1) + (f.rx.dbm ? " dBm" : " dBFS") : "–";
                case 9:
                    return f.fcs == Fcs::Good ? "OK" : f.fcs == Fcs::Bad ? "Fehler" : "–";
                case 10:
                    return f.info;
            }
            return {};
        }

        void filter(const Frames& all, QString kind, QString mac)
        {
            beginResetModel();
            rows.clear();
            for (auto& f : all)
                if (f.matches(kind, mac))
                    rows.push_back(f);
            endResetModel();
        }
    };

    class Graph : public QWidget
    {
    public:
        QString title, axis;
        std::vector<double> series;
        std::vector<IQ> dots;

        Graph()
        {
            setMinimumSize(220, 135);
        }

        void paintEvent(QPaintEvent*) override
        {
            QPainter p(this);
            p.fillRect(rect(), QColor("#0d1926"));
            p.setRenderHint(QPainter::Antialiasing);
            QRectF area = QRectF(rect()).adjusted(68, 39, -20, -32);
            p.setPen(cyan);
            p.drawText(16, 23, title);
            p.setPen(muted);
            p.drawText(rect().adjusted(0, 0, 0, -6), Qt::AlignHCenter | Qt::AlignBottom, axis);
            if (!dots.empty())
            {
                double length = std::min(area.width(), area.height());
                auto c = area.center();
                p.drawLine(c - QPointF(length / 2, 0), c + QPointF(length / 2, 0));
                p.drawLine(c - QPointF(0, length / 2), c + QPointF(0, length / 2));
                float peak = 1e-12f;
                for (auto z : dots)
                    peak = std::max(peak, std::abs(z));
                p.setPen(QPen(cyan, 3));
                for (auto z : dots)
                    p.drawPoint(c + QPointF(z.real(), -z.imag()) * (length * .48 / peak));
                return;
            }
            if (series.empty())
            {
                p.drawText(area, Qt::AlignCenter, "Keine Messwerte");
                return;
            }
            auto [low, high] = std::minmax_element(series.begin(), series.end());
            double lo = *low, hi = *high;
            if (lo == hi)
            {
                lo -= 1;
                hi += 1;
            }
            for (int k = 0; k <= 4; k++)
            {
                double y = area.top() + area.height() * k / 4;
                p.setPen(QColor("#24394e"));
                p.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
                p.setPen(muted);
                p.drawText(QRectF(0, y - 10, 61, 20), Qt::AlignRight | Qt::AlignVCenter, QString::number(hi - (hi - lo) * k / 4, 'g', 4));
            }
            QPolygonF line;
            for (size_t i = 0; i < series.size(); i++)
            {
                line << QPointF(area.left() + area.width() * i / std::max<size_t>(1, series.size() - 1),
                    area.bottom() - area.height() * ((series[i] - lo) / (hi - lo)));
            }
            p.setPen(QPen(cyan, 2));
            p.drawPolyline(line);
            p.setBrush(cyan);
            p.drawEllipse(line.last(), 3, 3);
        }
    };

    QPlainTextEdit* output()
    {
        auto* text = new QPlainTextEdit;
        text->setReadOnly(true);
        return text;
    }

    QString dump(const QByteArray& bytes)
    {
        QString text;
        for (int i = 0; i < bytes.size(); i += 16)
        {
            auto row = bytes.mid(i, 16);
            auto hex = row.toHex(' ').toUpper();
            for (char& c : row)
                if (c < 32 || c > 126)
                    c = '.';
            text += QString("%1   %2   %3\n").arg(i, 4, 16, QChar('0')).arg(QString::fromLatin1(hex), -47).arg(QString::fromLatin1(row));
        }
        return text;
    }
} // namespace

class ProtocolPage final : public MeasurementPage
{
    Table model;
    PeerKey session;
    QSettings prefs{"VectorRF", "VectorRF"};
    Schema fields;
    Frames history;
    QString origin = "Bereit";
    quint64 total = 0;
    QTimer tick;
    std::unique_ptr<Stream> stream;
    Snapshot rx;

public:
    ProtocolPage(QWidget* parent, bool simulation, bool preview);

    ~ProtocolPage() override
    {
        tick.stop();
        stream.reset();
    }
};

ProtocolPage::ProtocolPage(QWidget* parent, bool simulation, bool preview) : MeasurementPage(parent)
{

    this->setWindowTitle("VectorRF    /    Protocol Analyzer");
    this->resize(1330, 810);
    this->setMinimumSize(1080, 705);
    this->setStyleSheet(R"(
        QTableView {border:1px solid #25394c; alternate-background-color:#101c29;
          selection-background-color:#1b4658; selection-color:white;}
        QHeaderView::section {background:#192b3d;color:#abc4d8;border:0;padding:6px;}
        QPlainTextEdit {border:1px solid #263c50;background:#0d1926;padding:8px;font:14px Consolas;}
        QSpinBox {background:#1b2b3c;border:1px solid #34485c;padding:6px;}
    )");
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 14, 16, 12);
    layout->setSpacing(10);
    auto bar = [=, this]
    {
        auto* row = new QHBoxLayout;
        layout->addLayout(row);
        return row;
    };
    auto button = [](QString text)
    {
        auto* b = new QPushButton(text);
        b->setAutoDefault(false);
        return b;
    };
    auto* top = bar();
    auto* title = new QLabel("Protocol Analyzer");
    title->setStyleSheet("font:600 21px 'Segoe UI';color:white");
    top->addWidget(title);
    auto* tag = new QLabel("RX   /   TX gesperrt");
    tag->setStyleSheet("color:#58dbe3;padding-left:10px");
    top->addWidget(tag);
    top->addStretch();
    auto* source = new QComboBox;
    source->addItem("B220 Mini · RX");
    #ifdef VECTORRF_TEST
        source->addItem("Simulation");
    #endif
    source->setCurrentIndex(simulation ? 1 : 0);
    top->addWidget(source);
    auto* channel = new QComboBox;
    for (int i = 1; i <= 13; i++)
        channel->addItem(QString("K%1 · %2 MHz").arg(i).arg(2407 + 5 * i));
    channel->setCurrentIndex(5);
    top->addWidget(channel);
    auto* gain = new QSpinBox;
    gain->setRange(0, 60);
    gain->setValue(28);
    gain->setSuffix(" dB");
    gain->setToolTip("RX-Gain");
    top->addWidget(gain);
    auto* start = button("Start");
    start->setObjectName("live");
    start->setMinimumWidth(84);
    top->addWidget(start);
    auto* open = button("Datei öffnen");
    top->addWidget(open);
    auto* filters = bar();
    auto* kind = new QComboBox;
    kind->addItems({"Alle Typen", "ESP-NOW", "Beacon", "Action", "Geschützt"});
    filters->addWidget(kind);
    auto* mac = new QLineEdit;
    mac->setPlaceholderText("MAC · Sender oder Ziel");
    mac->setFixedWidth(202);
    filters->addWidget(mac);
    auto* stats = new QLabel;
    stats->setStyleSheet("color:#a7bed1;padding-left:8px");
    filters->addWidget(stats, 1);
    auto* csv = button("CSV");
    auto* json = button("JSON");
    filters->addWidget(csv);
    filters->addWidget(json);
    auto* table = new QTableView;
    table->setModel(&model);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setShowGrid(false);
    table->setAlternatingRowColors(true);
    table->verticalHeader()->hide();
    table->verticalHeader()->setDefaultSectionSize(28);
    table->horizontalHeader()->setStretchLastSection(true);
    int widths[] = {115, 60, 101, 163, 163, 58, 56, 68, 103, 64, 200};
    for (int i = 0; i < model.columnCount(); i++)
        table->setColumnWidth(i, widths[i]);
    layout->addWidget(table, 11);
    auto* tabs = new QTabWidget;
    layout->addWidget(tabs, 9);
    auto page = [=, this](QString title)
    {
        auto* w = new QWidget;
        auto* row = new QHBoxLayout(w);
        row->setContentsMargins(0, 10, 0, 0);
        tabs->addTab(w, title);
        return row;
    };
    auto* live = page("Nutzdaten");
    auto* variables = output();
    live->addWidget(variables, 2);
    auto* trend = new QVBoxLayout;
    live->addLayout(trend, 3);
    auto* field = new QComboBox;
    trend->addWidget(field);
    auto* graph = new Graph;
    graph->axis = "Letzte 256 Werte   /   Paketfolge";
    trend->addWidget(graph, 1);
    auto* hex = output();
    page("Hex / ASCII")->addWidget(hex);
    auto* config = page("Decoder");
    auto* editor = new QPlainTextEdit;
    config->addWidget(editor, 1);
    auto* controls = new QVBoxLayout;
    config->addLayout(controls);
    controls->addWidget(new QLabel("ESP-NOW · JSON\nOffsets ab Byte 0\nStandard: Little Endian"));
    auto* apply = button("Übernehmen");
    controls->addWidget(apply);
    auto* reset = button("Beispiel laden");
    controls->addWidget(reset);
    controls->addStretch();
    auto* channels = output();
    page("Kanalstatistik")->addWidget(channels);
    auto* security = page("ESP-NOW / LMK");
    auto* form = new QVBoxLayout;
    security->addLayout(form, 1);
    auto* peer = new QLineEdit;
    peer->setPlaceholderText("Peer-MAC   AA:BB:CC:DD:EE:FF");
    auto* secret = new QLineEdit;
    secret->setEchoMode(QLineEdit::Password);
    secret->setPlaceholderText("LMK   32 Hex-Zeichen");
    auto* useKey = button("Für diese Sitzung verwenden");
    auto* removeKey = button("LMK entfernen");
    auto* keyState = new QLabel("Keine LMK aktiv");
    form->addWidget(peer);
    form->addWidget(secret);
    form->addWidget(useKey);
    form->addWidget(removeKey);
    form->addWidget(keyState);
    form->addStretch();
    auto* help = new QLabel("Nur für eigene gekoppelte Geräte. Die LMK bleibt lokal im Arbeitsspeicher. "
                            "Sie gilt für einen Peer und wird beim Beenden von VectorRF verworfen. "
                            "Offene Nutzdaten erscheinen erst nach der CCMP-Prüfung. "
                            "CSV und JSON lassen entschlüsselte Nutzdaten aus.");
    help->setWordWrap(true);
    security->addWidget(help, 2);
    auto* rf = page("IQ-Analyse");
    auto* spectrum = new Graph;
    auto* symbols = new Graph;
    spectrum->title = "Spektrum · dBFS / Bin";
    spectrum->axis = "−11 MHz                 Kanalmitte                 +11 MHz";
    symbols->title = "DBPSK · Differenzsymbole";
    symbols->axis = "I / Q   ·   normiert";
    rf->addWidget(spectrum, 2);
    rf->addWidget(symbols, 1);
    auto* status = new QLabel;
    status->setStyleSheet("color:#9cb7ce");
    status->setTextFormat(Qt::PlainText);
    layout->addWidget(status);

    auto detail = [=, this]
    {
        int row = table->currentIndex().row();
        if (row < 0 || row >= model.rowCount())
        {
            variables->clear();
            hex->clear();
            return;
        }
        auto& f = model.rows[row];
        QString info = f.kind + "   " + f.info + "\n" + f.source + " → " + f.destination + "\n\n";
        if (f.fcs == Fcs::Bad)
            info += "FCS fehlerhaft";
        else if (f.kind == "Geschützt")
            info += "Inhalt geschützt";
        else if (f.kind == "ESP-NOW")
        {
            for (auto& def : fields)
                info += def.name.leftJustified(18) + "  " + def.read(f.payload).text + " " + def.unit + "\n";
        }
        variables->setPlainText(info);
        hex->setPlainText(f.payload.isEmpty() ? "Keine offenen Nutzdaten" : dump(f.payload));
    };
    auto plot = [=, this]
    {
        graph->series.clear();
        int i = field->currentIndex();
        if (i >= 0 && i < int(fields.size()))
        {
            const auto& def = fields[i];
            graph->title = def.name + "   " + def.unit;
            for (auto it = model.rows.rbegin(); it != model.rows.rend() && graph->series.size() < 256; it++)
            {
                if (it->kind != "ESP-NOW")
                    continue;
                auto v = def.read(it->payload);
                if (std::isfinite(v.number))
                    graph->series.push_back(v.number);
            }
            std::reverse(graph->series.begin(), graph->series.end());
        }
        graph->update();
    };
    auto loadSchema = [=, this](const QByteArray& bytes)
    {
        fields = schema(bytes);
        field->clear();
        for (auto& def : fields)
            field->addItem(def.name);
        detail();
        plot();
    };
    auto saved = preview ? defaults : prefs.value("protocol/schema", defaults).toByteArray();
    try
    {
        loadSchema(saved);
    }
    catch (const std::invalid_argument&)
    {
        saved = defaults;
        loadSchema(saved);
    }
    editor->setPlainText(QString::fromUtf8(saved));
    QObject::connect(apply, &QPushButton::clicked,
        [=, this]
        {
            try
            {
                auto bytes = editor->toPlainText().toUtf8();
                loadSchema(bytes);
                if (!preview)
                    prefs.setValue("protocol/schema", bytes);
                tabs->setCurrentIndex(0);
            }
            catch (const std::exception& e)
            {
                QMessageBox::warning(this, "Decoder", QString::fromUtf8(e.what()));
            }
        });
    QObject::connect(reset, &QPushButton::clicked,
        [=, this]
        {
            editor->setPlainText(QString::fromUtf8(defaults));
        });
    QObject::connect(field, &QComboBox::currentIndexChanged, plot);
    QObject::connect(table->selectionModel(), &QItemSelectionModel::currentRowChanged, detail);

    auto refresh = [=, this]
    {
        int selected = table->currentIndex().row();
        std::optional<Frame> pinned;
        if (selected >= 0 && selected + 1 < model.rowCount() && tick.isActive())
            pinned = model.rows[selected];
        model.filter(history, kind->currentIndex() ? kind->currentText() : QString(), mac->text().trimmed());
        int n = model.rowCount();
        csv->setEnabled(n > 0);
        json->setEnabled(n > 0);
        int errors = 0;
        struct Counts
        {
            int esp = 0, beacons = 0, total = 0, bad = 0;
        };
        QMap<int, Counts> summary;
        for (const auto& f : model.rows)
        {
            auto& count = summary[f.rx.channel];
            count.total++;
            count.esp += f.kind == "ESP-NOW";
            count.beacons += f.kind == "Beacon";
            if (f.fcs == Fcs::Bad)
            {
                count.bad++;
                errors++;
            }
        }
        double dt = n > 1 ? model.rows.back().rx.seconds - model.rows.front().rx.seconds : 0;
        stats->setText(QString("%1    ·    %2 / %3 Pakete    ·    %4 Pkt/s    ·    %5 FCS-Fehler")
                .arg(origin)
                .arg(n)
                .arg(total)
                .arg(dt > 0 ? QString::number((n - 1) / dt, 'f', 1) : "–")
                .arg(errors));
        QString overview = "Kanal      Pakete    ESP-NOW    Beacons    FCS-Fehler\n\n";
        for (auto it = summary.cbegin(); it != summary.cend(); ++it)
        {
            auto& c = it.value();
            overview += QString("%1 %2 %3 %4 %5\n")
                            .arg(it.key() ? QString::number(it.key()) : "–", 5)
                            .arg(c.total, 11)
                            .arg(c.esp, 10)
                            .arg(c.beacons, 10)
                            .arg(c.bad, 13);
        }
        channels->setPlainText(overview);
        if (n)
        {
            int target = n - 1;
            if (pinned)
            {
                for (int i = 0; i < n; i++)
                {
                    auto& f = model.rows[i];
                    if (f.rx.seconds == pinned->rx.seconds && f.source == pinned->source && f.sequence == pinned->sequence)
                    {
                        target = i;
                        break;
                    }
                }
            }
            table->selectRow(target);
            if (target == n - 1)
                table->scrollToBottom();
        }
        detail();
        plot();
    };
    QObject::connect(kind, &QComboBox::currentIndexChanged, refresh);
    QObject::connect(mac, &QLineEdit::textChanged, refresh);
    QObject::connect(useKey, &QPushButton::clicked,
        [=, this]
        {
            auto bytes = secret->text().toLatin1();
            bool ok = session.configure(peer->text(), bytes);
            bytes.fill(0);
            secret->clear();
            if (!ok)
            {
                QMessageBox::warning(this, "LMK", "Peer-MAC und exakt 32 Hex-Zeichen erforderlich. Bisherige Einstellung bleibt aktiv.");
                return;
            }
            keyState->setText("LMK aktiv für " + session.peer());
            for (auto& f : history)
                session.apply(f);
            refresh();
        });
    QObject::connect(removeKey, &QPushButton::clicked,
        [=, this]
        {
            session.clear();
            secret->clear();
            keyState->setText("Keine LMK aktiv");
            for (auto& f : history)
                session.apply(f);
            refresh();
        });
    auto state = [=, this]
    {
        bool running = tick.isActive();
        start->setText(running ? "Stopp" : "Start");
        source->setEnabled(!running);
        channel->setEnabled(!running);
        gain->setEnabled(!running && !source->currentIndex());
        open->setEnabled(!running);
        QString text = running ? "Aktiv" : "Gestoppt";
        if (origin == "Bereit")
            text = "Nur eigene Geräte und autorisierte Testnetze   ·   DSSS 1 Mbit/s   ·   lange Präambel   "
                   "·   22 MS/s";
        if (origin == "Simulation")
            text += "   ·   Simulierte Anwendungsdaten   ·   Kein Funkempfang";
        if (origin == "PCAP")
            text = "PCAP   ·   Zeit in Unix-Sekunden   ·   FCS „–“ bei unbekannter Prüfsumme";
        if (origin == "B220 RX" || origin == "CF32")
        {
            text += QString("   ·   22 MS/s   ·   %1 s   ·   %2 PLCP   ·   %3 Lücken   ·   %4 verworfen   ·  "
                            " Belegung > −45 dBFS   %5 %")
                        .arg(rx.samples / 22e6, 0, 'f', 2)
                        .arg(rx.headers)
                        .arg(rx.gaps)
                        .arg(rx.dropped)
                        .arg(rx.windows ? 100. * rx.busy / rx.windows : 0, 0, 'f', 1);
        }
        status->setText(text);
    };
    QObject::connect(source, &QComboBox::currentIndexChanged, state);
    auto clear = [=, this](QString label)
    {
        table->setCurrentIndex({});
        table->setColumnWidth(0, label == "PCAP" ? 177 : 115);
        origin = label;
        history.clear();
        total = 0;
        rx = {};
        spectrum->series.clear();
        symbols->dots.clear();
        spectrum->update();
        symbols->update();
    };
    auto update = [=, this]
    {
        if (stream)
        {
            rx = stream->poll();
            if (!rx.frames.empty())
            {
                for (auto& f : rx.frames)
                    session.apply(f);
                total += rx.frames.size();
                history.insert(history.end(), rx.frames.begin(), rx.frames.end());
            }
            spectrum->series.clear();
            for (float power : rx.spectrum)
                spectrum->series.push_back(10 * std::log10(std::max(1e-14f, power)));
            symbols->dots = rx.constellation;
            spectrum->update();
            symbols->update();
            if (rx.done)
            {
                tick.stop();
                stream.reset();
            }
        }
        else
        {
            #ifdef VECTORRF_TEST
                history.push_back(example(int(total++), channel->currentIndex() + 1));
            #endif
        }
        if (history.size() > 4096)
            history.erase(history.begin(), history.end() - 4096);
        if (origin == "Simulation" || !rx.frames.empty())
            refresh();
        state();
        if (!rx.error.isEmpty())
            QMessageBox::warning(this, "Empfang", rx.error);
    };
    QObject::connect(&tick, &QTimer::timeout, update);
    auto begin = [=, this](QString path)
    {
        bool demo = path.isEmpty() && source->currentIndex();
        clear(demo ? "Simulation" : path.isEmpty() ? "B220 RX" : "CF32");
        if (demo)
        {
            #ifdef VECTORRF_TEST
                for (int i = 0; i < 64; i++)
                    history.push_back(example(int(total++), channel->currentIndex() + 1));
            #endif
        }
        else
        {
            stream = std::make_unique<Stream>(channel->currentIndex() + 1, gain->value(), path);
        }
        tick.start(100);
        refresh();
        state();
    };
    QObject::connect(start, &QPushButton::clicked,
        [=, this]
        {
            if (tick.isActive())
            {
                tick.stop();
                stream.reset();
                state();
            }
            else
                begin({});
        });
    QObject::connect(open, &QPushButton::clicked,
        [=, this]
        {
            auto path = QFileDialog::getOpenFileName(
                this, "Eigene Aufnahme · CF32 mit 22 MS/s und gewähltem Kanal", {}, "Aufnahmen (*.pcap *.cap *.cf32)");
            if (path.isEmpty())
                return;
            if (path.endsWith(".cf32", Qt::CaseInsensitive))
            {
                begin(path);
                return;
            }
            try
            {
                auto frames = readPcap(path);
                clear("PCAP");
                history = std::move(frames);
                for (auto& f : history)
                    session.apply(f);
                total = history.size();
                refresh();
                state();
            }
            catch (const std::exception& e)
            {
                QMessageBox::warning(this, "PCAP", QString::fromUtf8(e.what()));
            }
        });
    auto save = [=, this](bool asJson)
    {
        auto rows = model.rows;
        auto path = QFileDialog::getSaveFileName(this, "Gefilterte Pakete speichern", {}, asJson ? "JSON (*.json)" : "CSV (*.csv)");
        if (path.isEmpty())
            return;
        try
        {
            saveFrames(path, rows, origin, asJson);
        }
        catch (const std::exception& e)
        {
            QMessageBox::warning(this, "Export", QString::fromUtf8(e.what()));
        }
    };
    QObject::connect(csv, &QPushButton::clicked,
        [=, this]
        {
            save(false);
        });
    QObject::connect(json, &QPushButton::clicked,
        [=, this]
        {
            save(true);
        });
    refresh();
    state();
    #ifdef VECTORRF_TEST
        if (simulation)
            begin({});
        if (preview)
        {
            tick.stop();
            this->setAttribute(Qt::WA_DontShowOnScreen);
            QTimer::singleShot(100, this,
                [=, this]
                {
                    bool ok = simulation && model.rowCount() == 64 && !graph->series.empty() && hex->toPlainText().contains("0000");
                    ok = ok && this->grab().save(QCoreApplication::applicationDirPath() + "/protocol.png");
                    kind->setCurrentIndex(1);
                    ok = ok && model.rowCount() == 51;
                    mac->setText("02:00:00:00:00:02");
                    ok = ok && !model.rowCount() && !csv->isEnabled();
                    kind->setCurrentIndex(2);
                    ok = ok && model.rowCount() == 13 && variables->toPlainText().contains("RF-Labor");
                    this->done(ok ? 0 : 3);
                });
        }
    #endif
    suspend = [=, this]
    {
        tick.stop();
        stream.reset();
        secret->clear();
        state();
    };
}

MeasurementPage* makeProtocolPage(QWidget* parent)
{
    return new ProtocolPage(parent, false, false);
}

int protocolAnalyzer(QWidget* parent, bool simulation, bool preview)
{
    ProtocolPage page(parent, simulation, preview);
    int result = page.exec();
    return preview ? result : 0;
}
