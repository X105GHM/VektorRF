#include "device/reference.h"
#include "device/profile.h"
#include "gui/display.h"
#include "local_api.h"
#include "gui/pages.h"
#include <QTabWidget>
#include "gui/usb.h"
#include "gui/packet_view.h"
#include "gui/vna.h"
#include "gui/protocol.h"
#include "spectrum/calibration.h"
#include <QApplication>
#include <QComboBox>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QOpenGLWidget>
#include <QOpenGLFunctions>
#include <QOpenGLContext>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QShortcut>
#include <QSettings>
#include <QTimer>
#include <QElapsedTimer>
#include <QVariantAnimation>
#include <QStyle>
#ifdef VECTORRF_TEST
    #include <QTemporaryDir>
#endif
#include <QDir>
#include <QDateTime>
#include <QStandardPaths>
#include <QButtonGroup>
#include <QGridLayout>
#include <QProgressBar>
#include <QStackedWidget>
#include <QTime>
#include <QDoubleSpinBox>
#include <QInputDialog>
#include <QSaveFile>
#include <QMessageBox>
#include <algorithm>
#include <optional>

namespace
{
    std::optional<double> frequency(QString input, double minimum = 70e6)
    {
        static const QRegularExpression pattern(
            R"(^\s*(\d+(?:[.,]\d+)?)\s*(ghz|mhz|khz|hz)?\s*$)", QRegularExpression::CaseInsensitiveOption);
        auto match = pattern.match(input);
        if (!match.hasMatch())
            return {};
        QString unit = match.captured(2).toLower();
        double scale = unit == "ghz" ? 1e9 : unit == "khz" ? 1e3 : unit == "hz" ? 1 : 1e6;
        double f = match.captured(1).replace(',', '.').toDouble() * scale;
        return f >= minimum && f <= 6e9 ? std::optional(f) : std::nullopt;
    }

    QLabel* label(QString text, QString style = {})
    {
        auto* widget = new QLabel(text);
        widget->setStyleSheet(style);
        return widget;
    }

    QComboBox* combo(QStringList values, int index = 0)
    {
        auto* box = new QComboBox;
        box->addItems(values);
        box->setCurrentIndex(index);
        return box;
    }

    // Animate only the function key accent. The selected panel is usable immediately.
    class FunctionKey final : public QPushButton
    {
        QVariantAnimation accent;

    public:
        explicit FunctionKey(QString text) : QPushButton(text)
        {
            setObjectName("function");
            setCheckable(true);
            accent.setStartValue(0.);
            accent.setEndValue(1.);
            accent.setDuration(125);
            accent.setEasingCurve(QEasingCurve::OutCubic);
            connect(&accent, &QVariantAnimation::valueChanged, this,
                [this]
                {
                    update(0, 0, width(), 3);
                });
            connect(this, &QPushButton::toggled, this,
                [this](bool on)
                {
                    accent.stop();
                    if (on && isVisible() && style()->styleHint(QStyle::SH_Widget_Animate, nullptr, this))
                        accent.start();
                });
        }

    protected:
        void paintEvent(QPaintEvent* e) override
        {
            QPushButton::paintEvent(e);
            if (!isChecked())
                return;
            int w = accent.state() == QAbstractAnimation::Running ? qRound(width() * accent.currentValue().toReal()) : width();
            QPainter p(this);
            p.fillRect((width() - w) / 2, 0, w, 3, QColor("#82c5ff"));
        }
    };

    QPixmap logo()
    {
        QPixmap pix(36, 32);
        pix.fill(Qt::transparent);
        QPainter p(&pix);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(QColor("#54e0e6"), 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolyline(QPolygonF{{2, 17}, {8, 17}, {13, 5}, {20, 27}, {25, 13}, {28, 17}, {34, 17}});
        return pix;
    }
} // namespace

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    app.setStyle("Fusion");
    #ifdef VECTORRF_PUBLIC_PACKAGE
        constexpr bool portable = true;
    #else
        const bool portable = qEnvironmentVariableIsSet("VECTORRF_PORTABLE");
    #endif
    if (portable)
    {
        QDir bundled(QCoreApplication::applicationDirPath() + "/../.local");
        const auto root = bundled.exists("reference/B220-Images") ? bundled : hardwareDirectory();
        auto images = root.absoluteFilePath("reference/B220-Images");
        qputenv("UHD_IMAGES_DIR", QDir::cleanPath(images).toLocal8Bit());
    }
    app.setStyleSheet(R"(
        QWidget {background:#20272d; color:#f1f3f5; font:14px "Segoe UI";}
        #head {background:#171d22;}
        #head QPushButton, #head QComboBox {min-height:26px; padding:0 10px;}
        #settingsBar,#settingsBar QLabel {background:#35424d;}
        QPushButton, QComboBox, QLineEdit, QDoubleSpinBox {
            background:qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 #536374,stop:1 #3b4855);
            border:1px solid #1b232a; border-top-color:#748390; border-left-color:#667380;
            min-height:30px; padding:0 9px; font-weight:500;
        }
        QComboBox QAbstractItemView {background:#28333f;selection-background-color:#1758a4;color:white;}
        QPushButton:hover,QComboBox:hover,QLineEdit:focus,QDoubleSpinBox:focus {
            background:#476a8c; border-color:#81bdff;
        }
        QPushButton:checked,QPushButton:pressed,QPushButton#live {
            background:#185998; border:1px solid #5497d1; color:white; font-weight:bold;
        }
        QPushButton:disabled,QComboBox:disabled {background:#333e47;color:#96a2ac; border:1px solid #47515c;}
        #function {font:bold 14px Arial; min-height:40px; padding:0 2px;}
        #function:checked {border-top:1px solid #5497d1; background:#235891;}
        #side {background:#101820;}
        #side QStackedWidget,#side QStackedWidget > QWidget {background:#192128;}
        #side QPushButton {min-height:54px; padding:0 4px; font-size:15px;}
        #side QPushButton:checked {border-left:5px solid #90ceff;}
        #field {
            background:qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 #516476,stop:1 #405264);
            border-top:1px solid #718291; border-bottom:1px solid #283542;
        }
        #field QLineEdit,#field QComboBox,#field QDoubleSpinBox {
            background:#32475a; font:bold 15px Arial; color:white;
            border:1px solid #32475a; min-height:31px; padding:0 4px;
        }
        #field QLineEdit:focus,#field QComboBox:focus,#field QDoubleSpinBox:focus {
            background:#124c86; border:1px solid #87cbff;
        }
        #field QComboBox:disabled,#field QDoubleSpinBox:disabled {background:#293744;color:#a6b5c2;}
        QProgressBar {background:#1b222a; border:1px solid #596d7d;}
        QProgressBar::chunk {background:#428ed5; width:6px; margin:1px;}
        QTabWidget::pane {border:1px solid #495a69;}
        QTabBar::tab {background:#374553; color:#e4edf2; padding:7px 10px; border-right:1px solid #232c35;}
        QTabBar::tab:selected {background:#235b93; color:white;}
        QDoubleSpinBox {padding:0 6px;}
        QToolTip {color:white;background:#25323d;padding:4px;}
    )");
    #ifdef VECTORRF_TEST
        const bool demo = app.arguments().contains("--trigger-demo");
        const bool simulated = demo || app.arguments().contains("--simulate");
    #else
        if (app.arguments().contains("--simulate") || app.arguments().contains("--trigger-demo"))
        {
            QMessageBox::information(nullptr, "VectorRF", "Dieser Build unterstützt nur Messhardware und eigene Aufnahmen.");
            return 2;
        }
        constexpr bool demo = false, simulated = false;
    #endif
    const int offline = app.arguments().indexOf("--vrf");
    if (offline > 0)
        return viewPackets(nullptr, app.arguments().value(offline + 1), app.arguments().contains("--preview"));
    if (app.arguments().contains("--vna") && app.arguments().contains("--preview"))
        return networkAnalyzer(nullptr, simulated, app.arguments().contains("--preview"));
    if (app.arguments().contains("--protocol") && app.arguments().contains("--preview"))
        return protocolAnalyzer(nullptr, simulated, app.arguments().contains("--preview"));
    Worker worker;
    QWidget window;
    window.setWindowTitle("VectorRF   /   Spectrum Analyzer");
    window.setWindowIcon(QIcon(logo()));
    window.setMinimumSize(1010, 675);
    window.resize(1360, 820);
    auto* root = new QVBoxLayout(&window);
    root->setContentsMargins(0, 0, 0, 0);
    auto* modes = new QTabWidget;
    modes->setObjectName("instruments");
    modes->setDocumentMode(true);
    auto* apiMode = combo({"API · Aus", "API · Lesen", "API · Steuern"});
    apiMode->setAccessibleName("Lokale API");
    apiMode->setToolTip("Zugriff für lokale Programme dieses Benutzerkontos. Steuern erlaubt Änderungen am Spektrum.");
    apiMode->setMinimumWidth(146);
    modes->setCornerWidget(apiMode, Qt::TopRightCorner);
    root->addWidget(modes);
    auto* spectrum = new QWidget;
    modes->addTab(spectrum, "Spektrum");
    auto* pulsePage = makePulsePage(modes);
    auto* protocolPage = makeProtocolPage(modes);
    auto* networkPage = makeVnaPage(modes);
    modes->addTab(pulsePage, "Funkimpulse");
    modes->addTab(protocolPage, "ESP-NOW / WLAN");
    modes->addTab(networkPage, "VNA");
    auto* layout = new QVBoxLayout(spectrum);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto* header = new QWidget;
    header->setObjectName("head");
    auto* bar = new QHBoxLayout(header);
    bar->setContentsMargins(5, 3, 4, 3);
    bar->setSpacing(2);
    auto* brand = label("VectorRF", "font: bold 16px Arial; color:white; padding:0 10px 0 6px;");
    bar->addWidget(brand);
    bar->addSpacing(10);
    auto* open = new QPushButton("VRF1 öffnen");
    open->setToolTip("Gespeichertes Spektrum öffnen (Strg+O)");
    bar->addWidget(open);
    auto* saveImage = new QPushButton("Bild sichern");
    bar->addWidget(saveImage);
    auto* full = new QPushButton("Vollbild");
    full->setToolTip("Vollbild umschalten (F11)");
    bar->addWidget(full);
    bar->addStretch();
    auto* storePreset = new QPushButton("SET");
    storePreset->setCheckable(true);
    storePreset->setToolTip("Aktuelle Spektrumeinstellungen speichern. SET drücken, dann P1 bis P4.");
    bar->addWidget(storePreset);
    std::array<QPushButton*, 4> presets{};
    for (int i = 0; i < 4; i++)
    {
        presets[i] = new QPushButton(QString("P%1").arg(i + 1));
        bar->addWidget(presets[i]);
    }
    bar->addStretch();
    auto* source = combo({"B220 Mini  /  RX"});
    #ifdef VECTORRF_TEST
        source->addItem("Simulation");
        source->setCurrentIndex(int(simulated));
    #else
        source->hide();
        bar->addWidget(label("B220 Mini  /  RX", "font-weight:600; padding:0 10px;"));
    #endif
    bar->addWidget(source);
    auto* usb = new QPushButton("USB-Test");
    bar->addWidget(usb);
    auto* rec = new QPushButton("●  REC");
    rec->setCheckable(true);
    rec->setEnabled(false);
    rec->setStyleSheet("QPushButton{color:#ffb1ad;font-weight:bold;} QPushButton:checked{background:#a72726;color:white;} "
                       "QPushButton:disabled{color:#808890;}");
    rec->setToolTip("Vollständiges Live-IQ als CF32 und JSON unter Dokumente / VectorRF speichern");
    bar->addWidget(rec);
    auto* pause = new QPushButton("Stopp");
    pause->setMinimumWidth(103);
    bar->addWidget(pause);
    layout->addWidget(header);

    auto* center = new QHBoxLayout;
    center->setSpacing(2);
    layout->addLayout(center, 1);
    auto* instrumentArea = new QVBoxLayout;
    instrumentArea->setSpacing(0);
    center->addLayout(instrumentArea, 1);
    auto* settingsBar = new QWidget;
    settingsBar->setObjectName("settingsBar");
    auto* values = new QGridLayout(settingsBar);
    values->setContentsMargins(9, 4, 6, 4);
    values->setHorizontalSpacing(8);
    values->setVerticalSpacing(2);
    auto readout = [&](int row, int column, QString name)
    {
        auto* key = label(name, "color:#c1ced9; font-weight:600;");
        auto* value = label("–", "color:white; font: bold 14px Arial;");
        values->addWidget(key, row, 2 * column);
        values->addWidget(value, row, 2 * column + 1);
        values->setColumnStretch(2 * column + 1, 1);
        return value;
    };
    auto* refVal = readout(0, 0, "Ref Level");
    auto* gainVal = readout(1, 0, "RF Gain");
    auto* rbwVal = readout(0, 1, "RBW");
    auto* vbwVal = readout(1, 1, "VBW");
    auto* rateVal = readout(0, 2, "Sample Rate");
    auto* inputVal = readout(1, 2, "Input");
    auto* fftVal = readout(0, 3, "FFT");
    auto* winVal = readout(1, 3, "Window");
    auto* mode = label("RX");
    mode->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    values->addWidget(mode, 0, 8, 2, 1);
    instrumentArea->addWidget(settingsBar);
    auto* graph = new SpectrumDisplay;
    instrumentArea->addWidget(graph, 1);
    auto* results = label("", "color:#f2f5f8; padding:3px 9px; background:#252e36; border-top:1px solid #56616c;");
    results->setMinimumWidth(1);
    results->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    instrumentArea->addWidget(results);
    auto* keys = new QHBoxLayout;
    keys->setSpacing(2);
    instrumentArea->addLayout(keys);

    auto* side = new QWidget;
    side->setObjectName("side");
    side->setFixedWidth(180);
    center->addWidget(side);
    auto* rail = new QVBoxLayout(side);
    rail->setContentsMargins(2, 0, 2, 2);
    rail->setSpacing(2);
    auto* menu = label("", "background:#1d2831; color:white; font:bold 15px Arial; padding:7px; "
                           "border-bottom:2px solid #438ace;");
    menu->setAlignment(Qt::AlignCenter);
    rail->addWidget(menu);
    auto* tabs = new QStackedWidget;
    rail->addWidget(tabs, 1);
    auto* buttons = new QButtonGroup(&window);
    QVBoxLayout* panel = nullptr;
    auto page = [&](QString caption, QString name)
    {
        auto* page = new QWidget;
        auto* pageLayout = new QVBoxLayout(page);
        pageLayout->setSpacing(2);
        pageLayout->setContentsMargins(0, 0, 0, 0);
        pageLayout->setAlignment(Qt::AlignTop);
        panel = pageLayout;
        int i = tabs->addWidget(page);
        auto* b = new FunctionKey(QString("F%1   %2").arg(i + 1).arg(caption));
        buttons->addButton(b, i);
        keys->addWidget(b, 1);
        auto select = [=]
        {
            tabs->setCurrentIndex(i);
            menu->setText(name);
            b->setChecked(true);
        };
        QObject::connect(b, &QPushButton::clicked, select);
        new QShortcut(QKeySequence(Qt::Key_F1 + i), &window,
            [=]
            {
                if (modes->currentWidget() == spectrum)
                    select();
            });
        if (!i)
            select();
    };
    auto field = [&](QString name, QWidget* widget)
    {
        auto* group = new QWidget;
        group->setObjectName("field");
        auto* line = new QVBoxLayout(group);
        line->setSpacing(0);
        line->setContentsMargins(1, 1, 1, 1);
        auto* title = label(name, "background:transparent; font:13px Arial; color:#e7edf4; padding:4px 1px 1px;");
        title->setAlignment(Qt::AlignCenter);
        line->addWidget(title);
        line->addWidget(widget);
        panel->addWidget(group);
    };
    auto key = [&](QString text, bool toggle = false)
    {
        auto* b = new QPushButton(text);
        b->setCheckable(toggle);
        panel->addWidget(b);
        return b;
    };
    auto spin = [&](QString name, double lo, double hi, double value, QString unit, int precision)
    {
        auto* box = new QDoubleSpinBox;
        box->setDecimals(precision);
        box->setRange(lo, hi);
        box->setValue(value);
        box->setKeyboardTracking(false);
        box->setSuffix(" " + unit);
        box->setAlignment(Qt::AlignCenter);
        field(name, box);
        return box;
    };
    page("FREQ", "Frequency");
    auto* freq = new QLineEdit("2437 MHz");
    freq->setAlignment(Qt::AlignCenter);
    freq->setToolTip("70 MHz bis 6 GHz · ohne Einheit in MHz · Enter für Live-Empfang");
    field("Center Frequency", freq);
    auto* span = new QLineEdit("2 MHz");
    span->setAlignment(Qt::AlignCenter);
    span->setToolTip("Span mit Einheit eingeben. Die Auflösung folgt dem sichtbaren Bereich.");
    field("Span", span);
    auto* live = key("Live");
    auto* sweep = key("Full Span\n70 MHz – 6 GHz");
    sweep->setToolTip("Sweep von 70 MHz bis 6 GHz. Betriebsart unter F2 wählen.");
    auto* channel = combo({"0  /  RX2"});

    auto settingsPath = portable ? QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) + "/receiver.ini"
                                 : QCoreApplication::applicationDirPath() + "/../.local/receiver.ini";
    #ifdef VECTORRF_TEST
        QTemporaryDir testSettings;
        if (app.arguments().contains("--test-presets"))
        {
            if (!testSettings.isValid())
                return 20;
            settingsPath = testSettings.filePath("receiver.ini");
        }
    #endif
    QSettings prefs(settingsPath, QSettings::IniFormat);
    prefs.beginGroup(qEnvironmentVariable("VECTORRF_SERIAL", "default"));
    int profile = std::clamp(prefs.value("profile", 0).toInt(), 0, int(rx::profiles.size()) - 1);
    auto* rate = new QComboBox;
    rate->addItem("Auto", 0.);
    for (double msps : {1., 2., 4., 8., 16.})
        rate->addItem(rx::name(msps), msps * 1e6);
    rate->setToolTip("Nur für REC, Trigger und Audio. Auto wählt die kleinste passende Rate.");
    field("IQ-Rate", rate);
    auto* tune = key("M1 → Center");
    auto* rt = key("Kurze Messzeit", true);
    rt->setToolTip("Spitzenwerte über 8 statt 64 FFTs. Höhere Zeitauflösung bei breiten Bereichen.");
    page("SPAN", "Frequency Range");
    auto* startHz = new QLineEdit;
    auto* stopHz = new QLineEdit;
    for (auto* b : {startHz, stopHz})
        b->setAlignment(Qt::AlignCenter);
    field("Start Frequency", startHz);
    field("Stop Frequency", stopHz);
    auto* applyRange = key("Bereich übernehmen");
    auto* half = key("Span ÷ 2");
    auto* twice = key("Span × 2");
    auto* digitalZoom = key("Digitaler Zoom", true);
    digitalZoom->setChecked(true);
    digitalZoom->setToolTip("LO beim Zoomen möglichst festhalten. Ausschalten stimmt die analoge Mitte neu ab.");
    auto* sweepMode = combo({"Fortlaufend", "Einzeln"});
    sweepMode->setToolTip("Über 40 MHz oder für mehr Messpunkte werden zeitversetzte Teilbereiche erfasst.");
    field("Sweep", sweepMode);
    auto* all = key("Full Span");
    QObject::connect(all, &QPushButton::clicked, sweep, &QPushButton::click);
    page("AMPT", "Amplitude");
    field("RF Input", channel);
    QStringList gains;
    for (int i = 0; i <= 70; ++i)
        gains << QString::number(i) + " dB";
    auto* gain = combo(gains, 28);
    field("RF Gain", gain);
    auto* level = combo({"0 dBFS", "-10 dBFS", "-20 dBFS", "-30 dBFS", "-40 dBFS", "-50 dBFS"});
    field("Reference Level", level);
    auto* fit = key("Pegel einpassen");
    fit->setToolTip("Skala einmalig an die höchste sichtbare Spitze anpassen. RF Gain bleibt unverändert.");
    fit->setEnabled(false);
    QObject::connect(fit, &QPushButton::clicked,
        [=]
        {
            level->setCurrentIndex(-graph->suggestedReference() / 10);
        });
    auto* calibrate = key("Pegel abgleichen");
    auto* uncal = key("Abgleich löschen");
    auto* calInfo = label("Kanalpegel in dBFS", "padding:6px; color:#d5e0ee;");
    calInfo->setWordWrap(true);
    panel->addWidget(calInfo);
    page("BW", "Bandwidth");
    auto* rbw = combo({"Auto", "≤ 0.1 kHz", "≤ 0.3 kHz", "≤ 1 kHz", "≤ 3 kHz", "≤ 10 kHz", "≤ 30 kHz", "≤ 100 kHz"});
    field("RBW  /  ENBW", rbw);
    auto* vbw = combo({"Aus", "1 Hz", "3 Hz", "10 Hz", "30 Hz", "100 Hz", "300 Hz", "1000 Hz"});
    field("VBW", vbw);
    auto* size = combo({"Auto", "2048", "4096", "8192", "16384"});
    size->setToolTip("Auto nutzt die feinste Live-Auflösung. Mehr Messpunkte durch zeitversetzte Teilbereiche.");
    field("Messpunkte", size);
    auto* windowType = combo({"Hann", "Rechteck"});
    field("Window", windowType);
    auto* flatness = combo({"Auto", "Aus", "Schutzband"});
    flatness->setAccessibleName("Randausgleich");
    flatness->setToolTip("Auto korrigiert den gemessenen Randabfall im Live-Spektrum. "
                         "Aus zeigt die Rohpegel. Schutzband nutzt bei Bedarf einen zeitversetzten Sweep "
                         "ohne Randbins. Live, Audio und IQ wechseln von Schutzband auf Auto.");
    field("Randausgleich", flatness);
    auto* resolution = label("", "color:#66efff; padding:6px;");
    resolution->setWordWrap(true);
    panel->addWidget(resolution);
    page("TRACE", "Trace / Display");
    auto* trace = combo({"Clear / Write", "Max Hold", "Min Hold", "Average"});
    field("Trace 1", trace);
    auto* detector = combo({"Peak +", "Peak −", "RMS", "Sample"});
    detector->setToolTip("Detektor über die Spitzenwerte der eintreffenden FFT-Gruppen.");
    field("Detector", detector);
    auto* clear = key("Trace zurücksetzen");
    auto* hold = key("Trace 2\nMax Hold", true);
    auto* density = key("Persistenz", true);
    density->setToolTip("Belegung je Frequenz und Pegel. Blau selten, Rot häufig.");
    auto* waterfall = key("Wasserfall", true);
    waterfall->setChecked(true);
    QObject::connect(waterfall, &QPushButton::toggled,
        [=](bool enabled)
        {
            graph->waterfallVisible = enabled;
            graph->viewport()->update();
        });
    page("MKR", "Marker");
    auto* peak = key("Peak Search");
    auto* markerCenter = key("M1 → Center");
    QObject::connect(markerCenter, &QPushButton::clicked, tune, &QPushButton::click);
    auto* clearM2 = key("M2 löschen");
    QObject::connect(clearM2, &QPushButton::clicked, graph, &SpectrumDisplay::clearSecond);
    auto* hint = label("Klick    M1 setzen\nRechtsklick    M2\nDoppelklick    Abstimmen", "padding:6px; color:#d5e0ee;");
    hint->setWordWrap(true);
    panel->addWidget(hint);
    page("TRIG", "Trigger / IQ");
    auto* offset = spin("Channel Offset", -30720, 30720, demo ? 1000 : 0, "kHz", 3);
    auto* width = spin("Channel Width", .001, 61440, demo ? 250 : 1000, "kHz", 3);
    auto* threshold = spin("Trigger Level", -150, 0, demo ? -18 : -25, "dBFS", 1);
    auto* pre = spin("Pretrigger", 0, 100, 5, "ms", 0);
    auto* post = spin("Posttrigger", 0, 100, 5, "ms", 0);
    auto* arm = key("Einzeltrigger");
    arm->setToolTip("Hält beim ersten FFT-Bin über der Schwelle im Messkanal an. Stopp bricht ab.");
    auto* saveEvent = key("Trigger-IQ speichern");
    saveEvent->setEnabled(false);
    auto* capture = key("IQ sichern  /  250 ms");
    capture->setToolTip("250 ms Basisband als interleaved Float32-IQ speichern");
    page("DEMOD", "Demodulation");
    auto* modulation = new QComboBox;
    for (auto& m : audio::modes)
        modulation->addItem(QString::fromUtf8(m.label), QString::fromLatin1(m.id));
    modulation->setMaxVisibleItems(20);
    field("Modulation", modulation);
    auto* channelFilter = new QComboBox;
    channelFilter->setToolTip("Kanalfilter vor der Demodulation. Auto nutzt die Breite des gewählten Profils.");
    field("Kanalfilter", channelFilter);
    auto updateFilter = [&]
    {
        auto m = audio::Mode(modulation->currentIndex());
        auto name = [](int width)
        {
            return QString::number(width / 1e3, 'g', 5) + " kHz";
        };
        int width = audio::modes[int(m)].width;
        channelFilter->clear();
        channelFilter->addItem(width ? "Auto · " + name(width) : "Auto", width);
        channelFilter->setEnabled(width != 0);
        auto add = [&](std::initializer_list<int> values)
        {
            for (int w : values)
                channelFilter->addItem(name(w), w);
        };
        if (m == audio::Mode::WFM)
            add({120000, 150000, 180000, 192000, 200000});
        else if (audio::sideband(m))
            add({1800, 2100, 2400, 2700, 3000, 3300});
        else
            add({5000, 6250, 8330, 10000, 12000, 12500, 15000, 17000, 20000, 25000});
    };
    QObject::connect(modulation, &QComboBox::currentIndexChanged, updateFilter);
    updateFilter();
    auto* volume = spin("Lautstärke", 0, 100, 10, "%", 0);
    volume->setSingleStep(5);
    auto* audioTune = key("M1 → Center");
    auto* mute = key("Stumm", true);
    mute->setToolTip("Stummschaltung umschalten. Die Demodulation bleibt aktiv.");
    auto* voice = key("Sprachfilter\n300 Hz – 3,4 kHz", true);
    auto* squelch = key("Rauschsperre", true);
    auto* gateLevel = spin("Öffnen ab", -120, -5, -65, "dBFS", 0);
    QObject::connect(voice, &QPushButton::toggled,
        [&](bool on)
        {
            worker.speech = on;
        });
    QObject::connect(squelch, &QPushButton::toggled,
        [&](bool on)
        {
            worker.squelch = on;
        });
    QObject::connect(gateLevel, &QDoubleSpinBox::valueChanged,
        [&](double value)
        {
            worker.squelchDb = int(value);
        });
    auto* audioInfo = label("48 kHz mono\nStandardausgang\nAuf den Träger in der Mitte abstimmen.", "padding:6px; color:#d5e0ee;");
    audioInfo->setMinimumHeight(64);
    audioInfo->setWordWrap(true);
    panel->addWidget(audioInfo);
    QObject::connect(audioTune, &QPushButton::clicked, tune, &QPushButton::click);
    auto adjustVolume = [&]
    {
        worker.volume = mute->isChecked() ? 0 : int(volume->value());
    };
    QObject::connect(volume, &QDoubleSpinBox::valueChanged, adjustVolume);
    QObject::connect(mute, &QPushButton::toggled, adjustVolume);
    auto updateAudioControls = [&]
    {
        bool on = modulation->currentIndex() != 0;
        for (auto* b : {mute, voice, squelch})
            b->setEnabled(on);
        volume->setEnabled(on);
        gateLevel->setEnabled(on && squelch->isChecked());
    };
    QObject::connect(modulation, &QComboBox::currentIndexChanged, updateAudioControls);
    QObject::connect(squelch, &QPushButton::toggled, updateAudioControls);
    updateAudioControls();
    auto* info = label("", "background:#1c252d; color:#e5e9ec; font:13px Arial; padding:4px;");
    info->setWordWrap(true);
    info->setMinimumWidth(1);
    info->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    info->setAlignment(Qt::AlignCenter);
    rail->addWidget(info);
    auto* footer = new QHBoxLayout;
    footer->setSpacing(2);
    auto* status = label("", "padding:3px 9px; color:#eef2f6; background:#404b55;");
    status->setFixedHeight(25);
    status->setMinimumWidth(1);
    status->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    footer->addWidget(status, 1);
    // Keep an invalid entry readable across live frame updates.
    QElapsedTimer inputWarning;
    auto warn = [&](const QString& message)
    {
        inputWarning.start();
        status->setText(message);
        status->setToolTip(message);
    };
    auto* progress = new QProgressBar;
    progress->setFixedSize(145, 20);
    progress->setTextVisible(false);
    progress->hide();
    footer->addWidget(progress);
    QString backend = "CPU";
    auto* renderer = label("CPU", "background:#26333e; padding:2px 6px; font:12px Arial; color:#d5e0ee;");
    footer->addWidget(renderer);
    auto* clockLabel = label("", "padding:2px 9px; color:#eef2f6; font:14px Consolas;");
    footer->addWidget(clockLabel);
    layout->addLayout(footer);
    QTimer clockTimer;
    auto setTime = [=]
    {
        clockLabel->setText(QTime::currentTime().toString("HH:mm:ss"));
    };
    QObject::connect(&clockTimer, &QTimer::timeout, setTime);
    setTime();
    clockTimer.start(1000);

    Settings s, eventSettings;
    QString recordingPath, lastRecording;
    Settings recordingSettings;
    auto* recState = label("", "color:#f3e0a1; padding:2px 6px;");
    recState->hide();
    footer->insertWidget(1, recState);
    auto finishRec = [&]
    {
        if (recordingPath.isEmpty())
            return;
        auto error = worker.recorder.finish();
        lastRecording = recordingPath;
        recordingPath.clear();
        rec->setChecked(false);
        recState->setText(error.isEmpty() ? QString("Gesichert  %1 MB").arg(worker.recorder.samples() * 8e-6, 0, 'f', 1) : "REC  " + error);
        recState->setToolTip(lastRecording);
    };
    QString calKey;
    double measured = 0;
    std::shared_ptr<const std::vector<IQ>> event;
    double lastCenter = 2437e6, lastSpan = demo ? 8e6 : 2e6;
    auto mhz = [](double hz)
    {
        return QString::number(hz / 1e6, 'f', 6) + " MHz";
    };
    auto spanText = [](double hz)
    {
        if (hz < 1000)
            return QString::number(hz, 'g', 8) + " Hz";
        if (hz < 1e6)
            return QString::number(hz / 1e3, 'g', 9) + " kHz";
        return QString::number(hz / 1e6, 'g', 10) + " MHz";
    };
    auto setRange = [&](double centerHz, double bandwidth)
    {
        freq->setText(mhz(centerHz));
        span->setText(spanText(bandwidth));
        startHz->setText(mhz(centerHz - bandwidth / 2));
        stopHz->setText(mhz(centerHz + bandwidth / 2));
    };
    setRange(lastCenter, lastSpan);
    auto iqRate = [&]
    {
        return rate->currentData().toDouble();
    };
    auto autoResolution = [&]
    {
        size->setCurrentIndex(0);
        rbw->setCurrentIndex(0);
    };
    double requestedWidth = width->value();
    QObject::connect(width, &QDoubleSpinBox::valueChanged,
        [&](double value)
        {
            requestedWidth = value;
        });
    bool firstFrame = true;
    qint64 runId = 0, frameId = 0, receivedMs = 0;
    QString rxError;
    auto run = [&](QString file = {}, bool trigger = false, bool record = false, bool zoom = false) -> bool
    {
        auto f = frequency(freq->text()), bandwidth = frequency(span->text(), 1.);
        if (!f || !bandwidth || *bandwidth > 5930e6 || *f - *bandwidth / 2 < 70e6 || *f + *bandwidth / 2 > 6e9)
        {
            warn("Start und Stop müssen zwischen 70 MHz und 6 GHz liegen. Einheit prüfen.");
            setRange(s.center, s.span > 0 ? s.span : lastSpan);
            return false;
        }
        bool sim = source->currentIndex() == 1;
        double target = rbw->currentIndex() ? rbw->currentText().section(' ', 1, 1).toDouble() * 1e3 : 0.;
        bool raw = trigger || record || !file.isEmpty();
        bool audio = modulation->currentIndex() != 0 && !raw && *bandwidth <= 16e6;
        sa::Plan planned;
        auto edge = sa::Flatness(flatness->currentIndex());
        if ((raw || audio) && edge == sa::Flatness::Guard)
            edge = sa::Flatness::Auto;
        planned.flatness = edge;
        if (!sim)
        {
            try
            {
                planned = sa::plan(*f, *bandwidth, size->currentIndex() ? size->currentText().toInt() : 0, target,
                    windowType->currentIndex() == 1, rt->isChecked(), raw || audio, iqRate(), audio ? 384000. : 0., edge);
                if (digitalZoom->isChecked() && (zoom || *f == s.center) && s.view.steps == 1 && s.view.points && planned.steps == 1)
                {
                    const auto& previous = s.view.radio;
                    planned.reuseClock(previous.clock);
                    planned.anchorLO(previous.loHz ? previous.loHz : previous.center);
                }
            }
            catch (const std::exception& e)
            {
                warn(QString::fromUtf8(e.what()));
                setRange(s.center, s.span > 0 ? s.span : lastSpan);
                if (!s.running)
                {
                    graph->notice = status->text();
                    graph->viewport()->update();
                }
                return false;
            }
        }
        flatness->setCurrentIndex(int(edge));
        const bool scan = sim ? *bandwidth > 8e6 : planned.steps > 1;
        finishRec();
        rec->setEnabled(false);
        s.center = *f;
        s.span = *bandwidth;
        if (!scan)
        {
            lastCenter = s.center;
            lastSpan = s.span;
        }
        setRange(s.center, s.span);
        if (scan || *bandwidth > 16e6 || trigger || !file.isEmpty())
            modulation->setCurrentIndex(0);
        if (scan)
        {
            rt->setChecked(false);
            density->setChecked(false);
        }
        s.audioMode = audio::Mode(modulation->currentIndex());
        s.audioWidth = channelFilter->currentData().toInt();
        audioInfo->setText(s.audioMode == audio::Mode::Off ? "48 kHz mono · Center auf den Träger abstimmen."
                           : audio::digital(s.audioMode)   ? "Digitaldecoder startet …"
                                                           : "Kanalfilter aktiv");
        s.running = true;
        s.simulation = source->currentIndex() == 1;
        s.sweep = scan;
        s.repeatSweep = scan && !sim && sweepMode->currentIndex() == 0;
        s.channel = channel->currentIndex();
        s.gain = gain->currentIndex();
        s.view = planned;
        s.rate = sim ? 8e6 : planned.radio.rate;
        auto& a = s.analysis;
        a.gpu = false;
        a.window = Window(windowType->currentIndex());
        a.mode = sa::Mode(trace->currentIndex());
        a.detector = sa::Detector(detector->currentIndex());
        a.vbwHz = vbw->currentText().section(' ', 0, 0).toDouble();
        a.overlap = sim && rt->isChecked() && !scan;
        a.persistence = density->isChecked() && !scan;
        if (!sim && !scan)
        {
            // Narrow views can temporarily clip the measurement mask.
            // Preserve the requested width for zooming back out.
            const double limit = std::floor(planned.actualSpan()) / 1e3;
            QSignalBlocker quiet(width);
            width->setValue(offset->value() ? requestedWidth : std::min(requestedWidth, limit));
            width->setToolTip(width->value() < requestedWidth
                                  ? QString("Auf den Span begrenzt. Eingestellt sind %1 kHz.").arg(requestedWidth)
                                  : QString("Messkanal für Leistung und Trigger. Der Audiofilter steht unter F8."));
        }
        a.offsetHz = offset->value() * 1e3;
        a.widthHz = width->value() * 1e3;
        a.trigger = trigger;
        if (trigger || s.simulation != eventSettings.simulation)
        {
            event.reset();
            saveEvent->setEnabled(false);
        }
        a.preMs = int(pre->value());
        a.postMs = int(post->value());
        a.thresholdDb = threshold->value();
        s.targetRbw = target;
        s.size = sim ? 4096 : 1024;
        s.bits = 16;
        s.frameBytes = 0;
        vbw->setEnabled(!scan);
        detector->setEnabled(!scan);
        trace->setEnabled(!scan);
        if (!sim)
        {
            resolution->setText(QString("%1 Punkte\nΔf  %2 Hz\n%3")
                    .arg(planned.points)
                    .arg(planned.spacing(), 0, 'f', 2)
                    .arg(scan ? QString("%1 Teilbereiche").arg(planned.steps) : "Live"));
        }
        s.capture = file;
        usb->setEnabled(!s.simulation && file.isEmpty());
        channel->setEnabled(false);
        ++runId;
        firstFrame = true;
        rxError.clear();
        if (zoom)
            graph->beginZoom(s.center, s.span);
        else
            graph->clearTrace();
        fit->setEnabled(false);
        graph->notice = s.simulation ? "Simulation startet …"
                        : scan       ? QString("Sweep startet  ·  %1 Abstimmungen").arg(planned.steps)
                                     : QString("Empfang wird abgestimmt  ·  %1").arg(spanText(s.span));
        mode->setStyleSheet(s.simulation ? "color:#ffe569;font-weight:bold" : "color:#c1ffc7;font-weight:bold");
        mode->setText((s.simulation ? "SIMULATION" : "RX") + QString("\n") +
                      (scan                 ? "SWEEP"
                          : trigger         ? "TRIGGER"
                          : !file.isEmpty() ? "IQ REC"
                          : a.overlap       ? "RT 50 %"
                                            : "LIVE"));
        progress->setVisible(scan);
        progress->setRange(0, 100);
        progress->setValue(0);
        refVal->setText(level->currentText());
        gainVal->setText(gain->currentText());
        inputVal->setText(s.simulation ? "SIM" : channel->currentText());
        fftVal->setText(QString::number(s.size));
        winVal->setText(windowType->currentText());
        rateVal->setText(rx::name(s.rate / 1e6));
        rbwVal->setText("–");
        vbwVal->setText("–");
        results->setText(scan ? "Sweep   ·   Zeitversetzte Messung" : "Warte auf Spektraldaten …");
        calKey.clear();
        calibrate->setEnabled(false);
        uncal->setEnabled(false);
        calInfo->setText(s.simulation ? "Simulation · nur dBFS" : "Kanalpegel in dBFS");
        pause->setText("Stopp");
        info->setText(scan ? "Sweep\nZeitversetzt" : "Klick setzt M1\nDoppelklick stimmt ab");
        tune->setEnabled(false);
        markerCenter->setEnabled(false);
        audioTune->setEnabled(false);
        capture->setEnabled(false);
        peak->setEnabled(false);
        inputWarning.invalidate();
        status->setText(graph->notice);
        worker.apply(s);
        return true;
    };
    // Profile selection only restores spectrum controls. Never start a
    // recording, arm a trigger or enable a loudspeaker on recall.
    const std::pair<QString, QComboBox*> choices[] = {{"gain", gain}, {"reference", level}, {"window", windowType}, {"points", size},
        {"flatness", flatness}, {"rbw", rbw}, {"vbw", vbw}, {"trace", trace}, {"detector", detector}, {"iq", rate}, {"sweep", sweepMode}};
    const std::pair<QString, QDoubleSpinBox*> maskFields[] = {
        {"width", width}, {"offset", offset}, {"threshold", threshold}, {"pre", pre}, {"post", post}};
    const std::pair<QString, QPushButton*> flags[] = {
        {"fast", rt}, {"hold", hold}, {"density", density}, {"waterfall", waterfall}, {"digitalZoom", digitalZoom}};
    std::array<QVariantMap, 4> profiles;
    auto describePreset = [&](int i)
    {
        const auto& p = profiles[i];
        presets[i]->setToolTip(
            p.isEmpty() ? "Frei  ·  Mit SET belegen"
                        : QString("%1  ·  Span %2  ·  %3 dB  ·  Strg+%4")
                              .arg(mhz(p["center"].toDouble()), spanText(p["span"].toDouble()), p["gain"].toString().section(' ', 0, 0))
                              .arg(i + 1));
        presets[i]->setStyleSheet(p.isEmpty() ? "color:#a1adba;" : "color:#66efff;");
    };
    for (int i = 0; i < 4; i++)
    {
        const auto path = QString("spectrumPresets/%1").arg(i + 1);
        profiles[i] = prefs.value(path).toMap();
        describePreset(i);
        QObject::connect(presets[i], &QPushButton::clicked,
            [&, i, path]
            {
                auto& p = profiles[i];
                if (storePreset->isChecked())
                {
                    storePreset->setChecked(false);
                    if (s.span <= 0)
                        return;
                    p = {{"center", s.center}, {"span", s.span}};
                    for (auto& [name, box] : choices)
                        p[name] = box->currentText();
                    for (auto& [name, button] : flags)
                        p[name] = button->isChecked();
                    for (auto& [name, field] : maskFields)
                        p[name] = field->value();
                    p["width"] = requestedWidth;
                    prefs.setValue(path, p);
                    prefs.sync();
                    describePreset(i);
                    return;
                }
                if (p.isEmpty() || !recordingPath.isEmpty())
                    return;
                for (auto& [name, box] : choices)
                {
                    int index = box->findText(p.value(name).toString());
                    box->setCurrentIndex(index < 0 ? 0 : index);
                }
                for (auto& [name, button] : flags)
                    button->setChecked(p.value(name, button == digitalZoom).toBool());
                for (auto& [name, field] : maskFields)
                {
                    QSignalBlocker blocker(field);
                    field->setValue(p.value(name, field->value()).toDouble());
                }
                requestedWidth = width->value();
                modulation->setCurrentIndex(0);
                setRange(p["center"].toDouble(), p["span"].toDouble());
                run();
            });
        new QShortcut(QKeySequence(QString("Ctrl+%1").arg(i + 1)), &window,
            [&, i]
            {
                if (modes->currentIndex())
                    return;
                storePreset->setChecked(false);
                presets[i]->click();
            });
    }
    QObject::connect(rec, &QPushButton::clicked,
        [&](bool on)
        {
            if (!on)
            {
                finishRec();
                if (s.audioMode == audio::Mode::Off && s.running)
                    run();
                return;
            }
            QDir folder(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation));
            if (!folder.mkpath("VectorRF") || !folder.cd("VectorRF"))
            {
                rec->setChecked(false);
                status->setText("Aufnahmeordner nicht verfügbar");
                return;
            }
            if (!s.view.radio.withIq)
            {
                if (!run({}, false, true))
                {
                    rec->setChecked(false);
                    return;
                }
                recordingSettings = s;
            }
            recordingPath = folder.filePath(QString("B220_%1Hz_%2sps_RX%3_%4.cf32")
                    .arg(recordingSettings.center, 0, 'f', 0)
                    .arg(recordingSettings.rate, 0, 'f', 0)
                    .arg(recordingSettings.channel)
                    .arg(QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss_zzz")));
            worker.recorder.begin(recordingPath, recordingSettings);
            recState->setToolTip(recordingPath);
            recState->setText("REC startet");
            recState->show();
        });
    auto stop = [&]
    {
        graph->cancelZoom();
        finishRec();
        rec->setEnabled(false);
        s.running = false;
        worker.apply(s);
        mode->setText(s.simulation ? "SIMULATION\nSTOPP" : "STOPP");
        progress->hide();
        pause->setText("Fortsetzen");
        capture->setEnabled(false);
        usb->setEnabled(!s.simulation);
        calibrate->setEnabled(false);
        status->setText("Angehalten  ·  Letzte Anzeige eingefroren");
    };
    auto preferLive = [&]
    {
        if (flatness->currentIndex() == int(sa::Flatness::Guard))
            flatness->setCurrentIndex(int(sa::Flatness::Auto));
    };
    auto liveRange = [&](double hz)
    {
        preferLive();
        autoResolution();
        double widthHz = std::min(lastSpan, vrf::maxClockHz);
        setRange(std::clamp(hz, 70e6 + widthHz / 2, 6e9 - widthHz / 2), widthHz);
    };
    graph->zoom = [&](double hz, double spanHz)
    {
        if (!recordingPath.isEmpty() || s.analysis.trigger || !s.capture.isEmpty())
            return;
        autoResolution();
        setRange(std::clamp(hz, 70e6 + spanHz / 2, 6e9 - spanHz / 2), spanHz);
        if (!run({}, false, false, true))
            graph->cancelZoom();
    };
    graph->tune = [&](double hz)
    {
        liveRange(hz);
        run();
    };
    QObject::connect(live, &QPushButton::clicked,
        [&]
        {
            preferLive();
            if (s.sweep && s.span > vrf::maxClockHz)
                liveRange(lastCenter);
            else
                autoResolution();
            run();
        });
    QObject::connect(freq, &QLineEdit::returnPressed,
        [&]
        {
            if (s.sweep && s.span == 5930e6 && frequency(freq->text()))
                liveRange(*frequency(freq->text()));
            run();
        });
    QObject::connect(span, &QLineEdit::returnPressed,
        [&]
        {
            run();
        });
    auto edges = [&]
    {
        auto lo = frequency(startHz->text()), hi = frequency(stopHz->text());
        if (!lo || !hi || *hi <= *lo)
        {
            warn("Start muss kleiner als Stop sein (70 MHz – 6 GHz).");
            return;
        }
        setRange((*hi + *lo) / 2, *hi - *lo);
        run();
    };
    QObject::connect(applyRange, &QPushButton::clicked, edges);
    for (auto* edit : {startHz, stopHz})
        QObject::connect(edit, &QLineEdit::returnPressed, edges);
    auto scaleSpan = [&](double factor)
    {
        const double maxSpan = 2 * std::min(s.center - 70e6, 6e9 - s.center);
        const double next = std::clamp(s.span * factor, std::min(10., maxSpan), maxSpan);
        if (next == s.span)
        {
            warn("Span am Limit. Mit F1 die Mittenfrequenz ändern oder unter F2 Start und Stop setzen.");
            return;
        }
        setRange(s.center, next);
        run({}, false, false, true);
    };
    QObject::connect(half, &QPushButton::clicked,
        [&]
        {
            scaleSpan(.5);
        });
    QObject::connect(twice, &QPushButton::clicked,
        [&]
        {
            scaleSpan(2);
        });
    QObject::connect(digitalZoom, &QPushButton::clicked,
        [&]
        {
            if (!s.sweep)
                run();
        });
    QObject::connect(sweepMode, &QComboBox::activated,
        [&]
        {
            if (s.sweep)
                run();
        });
    QObject::connect(sweep, &QPushButton::clicked,
        [&]
        {
            autoResolution();
            rt->setChecked(false);
            density->setChecked(false);
            setRange(3035e6, 5930e6);
            run();
        });
    for (auto* b : {rt, density, clear})
        QObject::connect(b, &QPushButton::clicked,
            [&]
            {
                if (s.sweep)
                    liveRange(lastCenter);
                run();
            });
    QObject::connect(modulation, &QComboBox::activated,
        [&]
        {
            if (modulation->currentIndex() && (s.sweep || s.span > 16e6))
            {
                autoResolution();
                double bw = std::min(2e6, s.span);
                setRange(std::clamp(s.center, 70e6 + bw / 2, 6e9 - bw / 2), bw);
            }
            if (!run())
                modulation->setCurrentIndex(int(s.audioMode));
        });
    QObject::connect(channelFilter, &QComboBox::activated,
        [&]
        {
            run();
        });
    QObject::connect(rbw, &QComboBox::activated,
        [&]
        {
            size->setCurrentIndex(0);
            run();
        });
    QObject::connect(size, &QComboBox::activated,
        [&]
        {
            rbw->setCurrentIndex(0);
            run();
        });
    QObject::connect(flatness, &QComboBox::activated,
        [&]
        {
            if (!recordingPath.isEmpty() || (s.running && (s.analysis.trigger || !s.capture.isEmpty())))
            {
                flatness->setCurrentIndex(int(s.view.flatness));
                warn("Vor dem Wechsel Aufnahme oder Trigger beenden.");
                return;
            }
            if (s.audioMode != audio::Mode::Off && flatness->currentIndex() == int(sa::Flatness::Guard))
            {
                flatness->setCurrentIndex(int(s.view.flatness));
                warn("Für Schutzband zuerst die Demodulation ausschalten.");
                return;
            }
            if (!run())
                flatness->setCurrentIndex(int(s.view.flatness));
        });
    for (auto* b : {windowType, vbw, detector, trace})
        QObject::connect(b, &QComboBox::activated,
            [&]
            {
                run();
            });
    for (auto* b : {offset, width, threshold, pre, post})
        QObject::connect(b, &QDoubleSpinBox::valueChanged,
            [&]
            {
                run();
            });
    QObject::connect(arm, &QPushButton::clicked,
        [&]
        {
            if (s.sweep || s.span > 16e6)
            {
                autoResolution();
                setRange(lastCenter, std::min(lastSpan, 2e6));
            }
            run({}, true);
        });
    QObject::connect(saveEvent, &QPushButton::clicked,
        [&]
        {
            if (!event)
                return;
            const auto data = event;
            const auto& a = eventSettings.analysis;
            auto name = QString("%1_trigger_%2Hz_%3sps_RX%4_%5dB_pre%6ms_N%7_post%8ms.cf32")
                            .arg(eventSettings.simulation ? "SIM" : "B220")
                            .arg(eventSettings.center, 0, 'f', 0)
                            .arg(eventSettings.rate, 0, 'f', 0)
                            .arg(eventSettings.channel)
                            .arg(eventSettings.gain)
                            .arg(a.preMs)
                            .arg(eventSettings.size)
                            .arg(a.postMs);
            auto path = QFileDialog::getSaveFileName(&window, "Letzten Trigger sichern", name, "Raw IQ (*.cf32)");
            if (path.isEmpty())
                return;
            QSaveFile out(path);
            qint64 bytes = qint64(data->size() * sizeof(IQ));
            if (!out.open(QIODevice::WriteOnly) || out.write(reinterpret_cast<const char*>(data->data()), bytes) != bytes || !out.commit())
                QMessageBox::warning(&window, "IQ-Export", out.errorString());
        });
    QObject::connect(calibrate, &QPushButton::clicked,
        [&]
        {
            if (calKey.isEmpty())
                return;
            auto key = calKey;
            double frozen = measured;
            bool ok = false;
            double known = QInputDialog::getDouble(&window, "Kanalpegel abgleichen",
                QString("Gemessene Kanalleistung  %1 dBFS\nNur mit stabiler, bekannter Quelle abgleichen.\n"
                        "Tatsächliche Leistung im Messkanal am RX-Eingang in dBm")
                    .arg(frozen, 0, 'f', 2),
                -60, -180, 30, 2, &ok);
            if (ok && key == calKey)
            {
                prefs.setValue(key, known - frozen);
                prefs.sync();
            }
        });
    QObject::connect(uncal, &QPushButton::clicked,
        [&]
        {
            if (!calKey.isEmpty())
            {
                prefs.remove(calKey);
                prefs.sync();
                uncal->setEnabled(false);
                calInfo->setText("Abgleich entfernt · dBFS");
                results->clear();
            }
        });
    QObject::connect(source, &QComboBox::activated,
        [&]
        {
            if (!frequency(freq->text()))
                freq->setText(QString::number(s.center / 1e6, 'f', 6) + " MHz");
            run();
        });
    QObject::connect(pause, &QPushButton::clicked,
        [&]
        {
            if (s.running)
                stop();
            else
                run();
        });
    QObject::connect(peak, &QPushButton::clicked, graph, &SpectrumDisplay::trackPeak);
    QObject::connect(tune, &QPushButton::clicked,
        [&]
        {
            if (graph->markerHz() > 0)
                graph->tune(graph->markerHz());
        });
    QObject::connect(hold, &QPushButton::toggled,
        [&](bool enabled)
        {
            graph->hold = enabled;
            graph->viewport()->update();
        });
    QObject::connect(level, &QComboBox::currentIndexChanged,
        [&](int i)
        {
            graph->setReference(-10 * i);
            refVal->setText(level->currentText());
        });
    for (auto* box : {channel, rate, gain})
        QObject::connect(box, &QComboBox::activated,
            [&]
            {
                run();
            });
    QObject::connect(capture, &QPushButton::clicked,
        [&]
        {
            double captureRate = recordingSettings.rate;
            if (!s.simulation)
            {
                try
                {
                    captureRate = sa::plan(s.center, s.span, 0, 0, false, false, true, iqRate()).radio.rate;
                }
                catch (const std::exception& e)
                {
                    warn(QString::fromUtf8(e.what()));
                    return;
                }
            }
            QString name = QString("%1_%2Hz_%3sps_RX%4_%5dB_%6.cf32")
                               .arg(s.simulation ? "SIM" : "B220")
                               .arg(recordingSettings.center, 0, 'f', 0)
                               .arg(captureRate, 0, 'f', 0)
                               .arg(recordingSettings.channel)
                               .arg(s.gain)
                               .arg(s.simulation ? "float" : "sc" + QString::number(s.bits));
            auto file = QFileDialog::getSaveFileName(&window, "250 ms IQ sichern", name, "Raw IQ (*.cf32)");
            if (!file.isEmpty())
                run(file);
        });
    QObject::connect(full, &QPushButton::clicked,
        [&]
        {
            if (window.isFullScreen())
                window.showNormal();
            else
                window.showFullScreen();
            full->setText(window.isFullScreen() ? "Fenster" : "Vollbild");
        });
    QObject::connect(saveImage, &QPushButton::clicked,
        [&]
        {
            QPixmap picture = window.grab();
            if (auto* gl = qobject_cast<QOpenGLWidget*>(graph->viewport()))
            {
                QPainter p(&picture);
                p.drawImage(gl->mapTo(&window, QPoint()), gl->grabFramebuffer());
            }
            auto path = QFileDialog::getSaveFileName(&window, "Messbild speichern", "VectorRF.png", "PNG (*.png)");
            if (!path.isEmpty() && !picture.save(path, "PNG"))
                QMessageBox::warning(&window, "Messbild", "PNG konnte nicht gespeichert werden.");
        });
    new QShortcut(QKeySequence("F11"), &window,
        [&]
        {
            full->click();
        });
    new QShortcut(QKeySequence("Ctrl+L"), &window,
        [&]
        {
            if (modes->currentIndex())
                return;
            buttons->button(0)->click();
            freq->setFocus();
            freq->selectAll();
        });
    new QShortcut(QKeySequence("Ctrl+P"), &window,
        [&]
        {
            if (!modes->currentIndex())
                pause->click();
        });
    QTimer tick;
    int previous = 0;
    bool resumeSpectrum = false, temporary = false;
    QObject::connect(modes, &QTabWidget::currentChanged,
        [&](int next)
        {
            if (next == previous)
                return;
            if (previous == 0 && !temporary)
            {
                resumeSpectrum = s.running && !s.analysis.trigger && s.capture.isEmpty();
                tick.stop();
                stop();
                if (!worker.waitIdle())
                {
                    status->setText("RX wird noch freigegeben. Bitte erneut wechseln.");
                    modes->setCurrentIndex(0);
                    tick.start();
                    return;
                }
            }
            for (auto* page : {pulsePage, protocolPage, networkPage})
                if (previous == modes->indexOf(page) && page->suspend)
                    page->suspend();
            previous = next;
            window.setWindowTitle("VectorRF    /    " + modes->tabText(next));
            if (next == 0 && !temporary)
            {
                if (resumeSpectrum)
                    run();
                tick.start();
            }
        });
    QObject::connect(open, &QPushButton::clicked,
        [&]
        {
            auto file = QFileDialog::getOpenFileName(&window, "VRF1 offline öffnen", {}, "VRF1 (*.vrf)");
            if (file.isEmpty())
                return;
            if (s.running)
                stop();
            temporary = true;
            viewPackets(modes, file, false);
            temporary = false;
            resumeSpectrum = false;
        });
    new QShortcut(QKeySequence("Ctrl+O"), &window,
        [&]
        {
            if (!modes->currentIndex())
                open->click();
        });
    QObject::connect(usb, &QPushButton::clicked,
        [&]
        {
            if (s.simulation)
                return;
            tick.stop();
            int selected = 0;
            for (size_t i = 0; i < rx::rates.size(); ++i)
                if (rx::rates[i] == prefs.value("msps", 8).toDouble())
                    selected = int(i);
            const bool resume = s.running;
            stop();
            results->clear();
            calKey.clear();
            uncal->setEnabled(false);
            mode->setText("RX   ·   USB-TEST");
            graph->clearTrace();
            status->setText("RX-Durchsatztest  ·  Nur Empfang");
            temporary = true;
            bool accepted = usbSettings(modes, worker, graph, s, profile, selected);
            temporary = false;
            if (modes->currentIndex() != 0)
            {
                worker.waitIdle();
                resumeSpectrum = resume;
                return;
            }
            if (accepted)
            {
                prefs.setValue("msps", rx::rates[selected]);
                prefs.setValue("profile", profile);
                prefs.sync();
                run();
            }
            else if (resume)
                run();
            else
            {
                stop();
                graph->clearTrace();
                graph->notice = "Mit Live oder Full Span starten";
                tune->setEnabled(false);
                markerCenter->setEnabled(false);
                audioTune->setEnabled(false);
                peak->setEnabled(false);
            }
            tick.start();
        });
    bool preview = app.arguments().contains("--preview");
    int frames = 0;
    Frame f;
    #ifdef VECTORRF_TEST
        api::LocalApi remote(QString("VectorRF-test-%1").arg(QCoreApplication::applicationPid()));
    #else
        api::LocalApi remote("VectorRF-v1");
    #endif
    remote.state = [&]
    {
        bool active = modes->currentWidget() == spectrum && !temporary && tick.isActive();
        bool complete = active && !firstFrame && !f.failed && !f.db.empty() && (!f.settings.sweep || f.progress == f.steps || f.done);
        bool busy = !recordingPath.isEmpty() || (s.running && (s.analysis.trigger || !s.capture.isEmpty())) ||
                    QApplication::activeModalWidget() != nullptr;
        return api::State{
            s, complete ? &f : nullptr, runId, frameId, receivedMs, graph->markerHz(), active, !recordingPath.isEmpty(), busy, rxError};
    };
    remote.command = [&](const QString& method, const api::Change& c) -> QString
    {
        if (method == "stop")
        {
            if (s.running)
                stop();
            return {};
        }
        if (method == "start" && s.running)
            return {};
        if (s.audioMode != audio::Mode::Off && (c.span > 16e6 || c.points > 1024 || !s.running || c.flatness == sa::Flatness::Guard))
            return "Demodulation zuerst in F8 ausschalten.";
        if ((c.detector != s.analysis.detector || c.trace != s.analysis.mode) &&
            (c.span > vrf::maxClockHz || c.points > 1024 || c.flatness == sa::Flatness::Guard))
            return "Detektor und Trace nur im Live-Betrieb ändern.";
        // Commit all settings together. Rejected requests restore both the
        // live receiver and the displayed selection without a second retune.
        const QList<QComboBox*> boxes{gain, windowType, size, rbw, detector, trace, flatness};
        QList<int> previous;
        for (auto* box : boxes)
            previous.append(box->currentIndex());
        const auto oldCenter = freq->text(), oldSpan = span->text(), oldStart = startHz->text(), oldStop = stopHz->text();
        setRange(c.center, c.span);
        gain->setCurrentIndex(c.gain);
        windowType->setCurrentIndex(c.window == Window::Rectangle ? 1 : 0);
        detector->setCurrentIndex(int(c.detector));
        trace->setCurrentIndex(int(c.trace));
        flatness->setCurrentIndex(int(c.flatness));
        if (c.points >= 0)
        {
            autoResolution();
            if (c.points)
                size->setCurrentText(QString::number(c.points));
        }
        if (run())
            return {};
        for (int i = 0; i < boxes.size(); ++i)
            boxes[i]->setCurrentIndex(previous[i]);
        freq->setText(oldCenter);
        span->setText(oldSpan);
        startHz->setText(oldStart);
        stopHz->setText(oldStop);
        return status->text();
    };
    QObject::connect(apiMode, &QComboBox::currentIndexChanged, &remote,
        [&](int i)
        {
            auto error = remote.setAccess(api::Access(i));
            if (!error.isEmpty())
            {
                apiMode->setCurrentIndex(0);
                warn(error);
                return;
            }
            apiMode->setStyleSheet(i == 2   ? "QComboBox{background:#764820;color:white;}"
                                   : i == 1 ? "QComboBox{background:#185998;color:white;}"
                                            : "");
        });
    auto refresh = [&]
    {
        if (!tick.isActive())
            return;
        if (!recordingPath.isEmpty())
        {
            if (!worker.recorder.running())
                finishRec();
            else
                recState->setText(QString("● REC  %1 s   %2 MB")
                        .arg(worker.recorder.samples() / s.rate, 0, 'f', 1)
                        .arg(worker.recorder.samples() * 8e-6, 0, 'f', 1));
        }
        if (!worker.take(f))
            return;
        if (f.failed)
        {
            rxError = f.message;
            stop();
            graph->clearTrace();
            fit->setEnabled(false);
            graph->notice = f.message;
            results->setText("Messung abgebrochen");
            status->setText(f.message);
            status->setToolTip(f.message);
            if (preview)
                app.exit(1);
            return;
        }
        ++frameId;
        receivedMs = QDateTime::currentMSecsSinceEpoch();
        graph->showFrame(f);
        fit->setEnabled(true);
        recordingSettings = f.settings;
        rec->setEnabled(!s.simulation && s.span <= 16e6 && !s.sweep && !s.analysis.trigger && s.capture.isEmpty() && !f.done);
        tune->setEnabled(true);
        markerCenter->setEnabled(true);
        audioTune->setEnabled(true);
        peak->setEnabled(true);
        capture->setEnabled(s.span <= 16e6 && !s.sweep && !s.analysis.trigger && s.capture.isEmpty());
        const auto& m = f.analysis;
        const auto& a = f.settings.analysis;
        const auto& actual = f.settings;
        renderer->setText(backend);
        if (s.sweep || firstFrame)
            info->setText(s.sweep ? QString("Sweep   %1 / %2\nZeitversetzt").arg(f.progress).arg(f.steps)
                                  : QString("%1 pts   ·   %2 Hz\n%3")
                                        .arg(f.db.size())
                                        .arg((f.high - f.low) / f.db.size(), 0, 'f', 1)
                                        .arg(a.trigger ? "Frequenzmaske aktiv" : QString("Peak ×%1").arg(actual.view.radio.groups())));
        if (s.sweep)
        {
            progress->setRange(0, f.steps);
            progress->setValue(f.progress);
        }
        if (firstFrame)
        {
            firstFrame = false;
            if (!actual.simulation)
            {
                auto detail = actual.sweep                                ? QString("Schutzband · %1 Teile").arg(f.steps)
                              : f.edgeBoostDb > 0                         ? QString("Rand +%1 dB").arg(f.edgeBoostDb, 0, 'f', 2)
                              : actual.view.flatness == sa::Flatness::Off ? "Rohpegel"
                                                                          : "Im Durchlassband";
                resolution->setText(
                    QString("%1 Punkte\nΔf  %2 Hz\n%3").arg(actual.view.points).arg(actual.view.spacing(), 0, 'f', 2).arg(detail));
                resolution->setToolTip(QString("FPGA-Takt %1 MHz · %2-fache Abtastung vor der FFT")
                        .arg(actual.view.radio.clock / 1e6)
                        .arg(qRound(actual.view.radio.clock / actual.view.radio.bandwidth())));
            }
            rateVal->setText(rx::name(actual.rate / 1e6));
            gainVal->setText(QString::number(actual.gain) + " dB");
            rbwVal->setText(m.rbwHz >= 1000 ? QString::number(m.rbwHz / 1e3, 'f', 3) + " kHz" : QString::number(m.rbwHz, 'f', 2) + " Hz");
            vbwVal->setText(s.sweep ? "–" : m.vbwHz ? QString::number(m.vbwHz, 'f', 1) + " Hz" : "Off");
            if (actual.targetRbw && m.rbwHz > actual.targetRbw * 1.0000001)
                rbwVal->setText(rbwVal->text() + " *");
        }
        QString channelPower = "Messkanal außerhalb / zu schmal";
        if (m.channelValid && !s.sweep)
        {
            measured = m.channelDb;
            channelPower = QString("Kanal (Peak)  %1 dBFS").arg(measured, 0, 'f', 2);
            calKey = sa::calibrationKey(f);
            if (!calKey.isEmpty() && prefs.group() != QString::fromLatin1(boardSerial()))
                calKey.prepend(QString::fromLatin1(boardSerial()) + '/');
            if (!calKey.isEmpty())
            {
                calibrate->setEnabled(measured > -150);
                auto calibrated = sa::calibratedDbm(prefs, calKey, measured);
                uncal->setEnabled(calibrated.has_value());
                calInfo->setText(calibrated ? "Einpunktabgleich · nur dieser Kanal" : "Kanalpegel in dBFS · ohne Abgleich");
                if (calibrated)
                    channelPower += QString("  ≈ %1 dBm").arg(*calibrated, 0, 'f', 2);
            }
            else
            {
                calibrate->setEnabled(false);
                uncal->setEnabled(false);
                if (!actual.simulation)
                    calInfo->setText("Abgleich inaktiv · nur dBFS");
            }
        }
        results->setText(s.sweep ? QString("Start   %1          Stop   %2          %3   /   zeitversetzt          %4 Abstimmungen")
                                       .arg(mhz(f.low), mhz(f.high), s.repeatSweep ? "Fortlaufend" : "Einzel-Sweep")
                                       .arg(f.steps)
                                 : QString("%1             Breite   %2 kHz             Δf   %3 kHz             %4")
                                       .arg(channelPower)
                                       .arg(a.widthHz / 1e3)
                                       .arg(a.offsetHz / 1e3)
                                       .arg(QString("Span  %1    ·    %2 Punkte").arg(spanText(f.high - f.low)).arg(f.db.size())));
        if (f.edgeBoostDb > 0)
            results->setText(results->text() + QString("   ·   Rand +%1 dB").arg(f.edgeBoostDb, 0, 'f', 2));
        if (f.done)
        {
            if (s.sweep)
                mode->setText(s.simulation ? "SIMULATION\nHOLD" : "RX\nHOLD");
            usb->setEnabled(!s.simulation);
            s.running = false;
            pause->setText("Wiederholen");
            if (m.event)
            {
                event = m.event;
                eventSettings = actual;
                saveEvent->setEnabled(true);
                mode->setText(actual.simulation ? "SIMULATION  ·  TREFFER" : "RX  ·  TREFFER");
                info->setText(QString("Treffer   %1 MHz   ·   %2 dBFS\n%3 IQ-Samples im Speicher")
                        .arg((actual.center + m.hitOffsetHz) / 1e6, 0, 'f', 6)
                        .arg(m.hitDb, 0, 'f', 2)
                        .arg(event->size()));
                f.message = QString("Triggergruppe ab Sample %1   ·   %2 ms Vorlauf   ·   %3 ms Nachlauf   · "
                                    "  IQ im Speicher")
                                .arg(m.hitSample)
                                .arg(a.preMs)
                                .arg(a.postMs);
                pause->setText("Live");
            }
            if (!s.capture.isEmpty())
            {
                mode->setText(s.simulation ? "SIMULATION   ·   STOPP" : "IQ   ·   STOPP");
                pause->setText("Live");
            }
        }
        const auto& radio = actual.view.radio;
        double payload = f.samplesPerSec * (vrf::packetBytes / (radio.packetSeconds() * radio.rate) + (radio.withIq ? 4 : 0));
        QString stats = s.simulation ? "SIMULATION"
                                     : QString("%1 FFT/s   ·   %2 MB/s   ·   %3 s   ·   Sequenz und Zeitstempel geprüft")
                                           .arg(qRound(f.fftPerSec))
                                           .arg(payload / 1e6, 0, 'f', 3)
                                           .arg(f.elapsed, 0, 'f', 1);
        if (!s.simulation && !f.samplesPerSec)
            stats = "RX   ·   Datenrate wird ermittelt …";
        if (!s.sweep && radio.loHz && std::abs(radio.loHz - s.center) > 1)
            stats += QString("  ·  LO %1").arg(mhz(radio.loHz));
        if (actual.audioMode != audio::Mode::Off)
        {
            QString state = audio::digital(actual.audioMode) ? (f.voiceSync ? "Sprache erkannt" : "Warte auf Sprache") : "48 kHz mono";
            if (worker.squelch && f.voiceDb < worker.squelchDb)
                state = "Rauschsperre zu";
            audioInfo->setText(QString("%1\nKanal  %2 dBFS").arg(state).arg(f.voiceDb, 0, 'f', 1));
            stats += QString("    |    Audio  %1    %2    Verworfen  %3")
                         .arg(modulation->currentText())
                         .arg(mute->isChecked() ? "Stumm" : QString::number(worker.volume.load()) + " %")
                         .arg(f.audioDrops);
        }
        if (!f.message.isEmpty() || !inputWarning.isValid() || inputWarning.hasExpired(3500))
        {
            status->setText(f.message.isEmpty() ? stats : f.message);
            status->setToolTip(status->text());
        }
        if (preview && ((!s.sweep && (++frames == 60 || f.elapsed >= 3)) || f.done || (s.repeatSweep && f.pass >= 2)))
        {
            tick.stop();
            QTimer::singleShot(80, &window,
                [&]
                {
                    QPixmap screenshot = window.grab();
                    if (auto* gl = qobject_cast<QOpenGLWidget*>(graph->viewport()))
                    {
                        QImage image = gl->grabFramebuffer();
                        if (image.isNull())
                        {
                            app.exit(3);
                            return;
                        }
                        QPainter p(&screenshot);
                        p.drawImage(gl->mapTo(&window, QPoint()), image);
                    }
                    if (s.simulation)
                    {
                        // A blank OpenGL viewport can still yield a valid PNG.
                        auto img = screenshot.toImage().convertToFormat(QImage::Format_RGB32);
                        int tracePixels = 0;
                        for (int y = 0; y < img.height(); ++y)
                        {
                            auto row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
                            for (int x = 0; x < img.width(); ++x)
                                if (qRed(row[x]) > 200 && qGreen(row[x]) > 155 && qBlue(row[x]) < 115)
                                    ++tracePixels;
                        }
                        if (tracePixels < 600)
                        {
                            app.exit(4);
                            return;
                        }
                    }
                    if (demo && (!event || !saveEvent->isEnabled()))
                    {
                        app.exit(5);
                        return;
                    }
                    app.exit(screenshot.save(QCoreApplication::applicationDirPath() + (demo ? "/trigger.png" : "/preview.png")) ? 0 : 1);
                });
        }
    };
    QObject::connect(&worker, &Worker::frameReady, &tick, refresh, Qt::QueuedConnection);
    // Fallback for recorder progress, even while no new spectrum has arrived.
    QObject::connect(&tick, &QTimer::timeout, refresh);
    if (app.arguments().contains("--demod"))
    {
        int i = app.arguments().indexOf("--demod");
        int selected = modulation->findData(app.arguments().value(i + 1).toLower());
        if (selected < 0)
            return 2;
        modulation->setCurrentIndex(selected);
        buttons->button(7)->click();
        mute->setChecked(true);
    }
    if (preview)
        window.setAttribute(Qt::WA_DontShowOnScreen);
    window.show();
    #ifdef VECTORRF_TEST
        if (app.arguments().contains("--test-controls"))
        {
            QTimer::singleShot(300, &window,
                [&]
                {
                    window.resize(1040, 700);
                    for (int i = 0; i < 8; i++)
                    {
                        buttons->button(i)->click();
                        if (tabs->currentIndex() != i || !tabs->currentWidget()->isVisible())
                        {
                            app.exit(30 + i);
                            return;
                        }
                    }
                    if (volume->isEnabled() || gateLevel->isEnabled())
                    {
                        app.exit(38);
                        return;
                    }
                    modulation->setCurrentIndex(int(audio::Mode::PMR));
                    if (channelFilter->currentData().toInt() != 12500 || !volume->isEnabled())
                    {
                        app.exit(39);
                        return;
                    }
                    squelch->click();
                    if (!gateLevel->isEnabled())
                    {
                        app.exit(40);
                        return;
                    }
                    modulation->setCurrentIndex(int(audio::Mode::USB));
                    if (channelFilter->currentData().toInt() != 2700)
                    {
                        app.exit(41);
                        return;
                    }
                    modulation->setCurrentIndex(0);
                    startHz->setText("325 MHz");
                    stopHz->setText("360 MHz");
                    applyRange->click();
                    if (s.center != 342.5e6 || s.span != 35e6)
                    {
                        app.exit(42);
                        return;
                    }
                    half->click();
                    if (s.span != 17.5e6)
                    {
                        app.exit(43);
                        return;
                    }
                    twice->click();
                    if (s.span != 35e6)
                    {
                        app.exit(44);
                        return;
                    }
                    stopHz->setText("324 MHz");
                    applyRange->click();
                    if (!inputWarning.isValid() || s.span != 35e6)
                    {
                        app.exit(45);
                        return;
                    }
                    app.exit(0);
                });
        }
        if (app.arguments().contains("--test-presets"))
        {
            QTimer::singleShot(100, &window,
                [&]
                {
                    storePreset->click();
                    presets[0]->click();
                    setRange(100e6, 1e6);
                    gain->setCurrentIndex(17);
                    flatness->setCurrentIndex(int(sa::Flatness::Off));
                    windowType->setCurrentIndex(1);
                    if (!run())
                    {
                        app.exit(21);
                        return;
                    }
                    storePreset->click();
                    presets[3]->click();
                    presets[0]->click();
                    if (s.center != 2437e6 || s.span != 2e6 || s.gain != 28 || s.view.flatness != sa::Flatness::Auto ||
                        s.analysis.window != Window::Hann)
                    {
                        app.exit(22);
                        return;
                    }
                    profiles[3] = QSettings(settingsPath, QSettings::IniFormat).value(prefs.group() + "/spectrumPresets/4").toMap();
                    presets[3]->click();
                    app.exit(s.center == 100e6 && s.span == 1e6 && s.gain == 17 && s.view.flatness == sa::Flatness::Off &&
                                     s.analysis.window == Window::Rectangle && !s.analysis.trigger && !worker.recorder.running()
                                 ? 0
                                 : 23);
                });
        }
        if (app.arguments().contains("--test-tabs"))
        {
            QTimer::singleShot(200, &window,
                [&]
                {
                    auto path = QCoreApplication::applicationDirPath();
                    for (auto* page : {pulsePage, protocolPage, networkPage})
                    {
                        modes->setCurrentWidget(page);
                        if (!page->isVisible() || page->isWindow() || page->window() != &window ||
                            !window.grab().save(path + QString("/tab%1.png").arg(modes->currentIndex())))
                        {
                            app.exit(6);
                            return;
                        }
                    }
                    modes->setCurrentWidget(spectrum);
                    if (!spectrum->isVisible() || !s.running)
                    {
                        app.exit(7);
                        return;
                    }
                    QDialog tool;
                    tool.setParent(modes);
                    QTimer::singleShot(40, &tool,
                        [&]
                        {
                            tool.accept();
                        });
                    if (toolPage(tool, "Test") != QDialog::Accepted || modes->currentWidget() != spectrum)
                        app.exit(8);
                    else
                        app.exit(0);
                });
        }
    #endif
    if (auto* gl = qobject_cast<QOpenGLWidget*>(graph->viewport()))
    {
        QTimer::singleShot(150, &window,
            [=, &backend]
            {
                if (!gl->isValid())
                {
                    renderer->setText("GL Fehler");
                    return;
                }
                gl->makeCurrent();
                auto* ctx = QOpenGLContext::currentContext();
                if (ctx)
                {
                    auto* name = ctx->functions()->glGetString(GL_RENDERER);
                    QString gpu = QString::fromLatin1(reinterpret_cast<const char*>(name)).section('/', 0, 0);
                    backend = "GL  " + gpu;
                    renderer->setText(backend);
                    renderer->setToolTip("Spektrumanzeige via OpenGL. Audiofilter und Demodulation auf der CPU.");
                }
                gl->doneCurrent();
            });
    }
    tick.start(250);
    rt->setChecked(demo || app.arguments().contains("--rt"));
    density->setChecked(demo || app.arguments().contains("--persistence"));
    if (rt->isChecked())
        buttons->button(demo ? 6 : 4)->click();
    auto option = [&](QString name, QString fallback)
    {
        auto i = app.arguments().indexOf(name);
        return i < 0 ? fallback : app.arguments().value(i + 1);
    };
    const int edgeIndex = QStringList{"auto", "off", "guard"}.indexOf(option("--flatness", "auto"));
    if (edgeIndex < 0)
        return 2;
    flatness->setCurrentIndex(edgeIndex);
    if (app.arguments().contains("--rate"))
    {
        bool ok = false;
        double value = option("--rate", "").toDouble(&ok);
        if (!ok || value <= 0 || value > 61.44)
            return 2;
        if (rate->findData(value * 1e6) >= 0)
            rate->setCurrentIndex(rate->findData(value * 1e6));
    }
    if (app.arguments().contains("--center") || app.arguments().contains("--span"))
    {
        freq->setText(option("--center", freq->text()));
        span->setText(option("--span", span->text()));
        auto centerValue = frequency(freq->text()), spanValue = frequency(span->text(), 1.);
        if (!centerValue || !spanValue || *centerValue - *spanValue / 2 < 70e6 || *centerValue + *spanValue / 2 > 6e9)
            return 2;
    }
    else if (app.arguments().contains("--fpga"))
        setRange(433.92e6, 8e6);
    else if (!app.arguments().contains("--live") && !app.arguments().contains("--demod") && !source->currentIndex() && !rt->isChecked() &&
             !density->isChecked())
        setRange(3035e6, 5930e6);
    if (app.arguments().contains("--protocol") || app.arguments().contains("--vna") || app.arguments().contains("--pulses"))
    {
        s.running = false;
        modes->setCurrentWidget(app.arguments().contains("--vna")      ? networkPage
                                : app.arguments().contains("--pulses") ? pulsePage
                                                                       : protocolPage);
        resumeSpectrum = true;
    }
    else if (!run({}, demo) && preview)
        return 2;
    auto apiOption = QStringList{"off", "read", "control"}.indexOf(option("--api", "off"));
    if (apiOption < 0)
        return 2;
    apiMode->setCurrentIndex(int(apiOption));
    if (apiMode->currentIndex() != apiOption)
        return 3;
    if (preview)
        QTimer::singleShot(60000, &app,
            [&]
            {
                app.exit(2);
            });
    QObject::connect(&app, &QCoreApplication::aboutToQuit, finishRec);
    return app.exec();
}
