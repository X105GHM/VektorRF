#include "pages.h"
#include "packet_view.h"
#include "display.h"
#include "transport/spectrum_packet.h"
#include <QApplication>
#include <QDialog>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QMessageBox>
#include <QSlider>
#include <QDoubleSpinBox>
#include <QVBoxLayout>
#include <QTimer>
#include <climits>

int viewPackets(QWidget* parent, const QString& path, bool preview) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || !file.size() || file.size() % vrf::packetBytes ||
        file.size() / vrf::packetBytes > INT_MAX) {
        if (!preview)
            QMessageBox::warning(parent, "VRF1", "Keine vollständige VRF1-Datei.");
        return 2;
    }
    const int count = int(file.size() / vrf::packetBytes);
    QDialog box(parent);
    box.setWindowTitle("VectorRF    /    VRF1 offline");
    box.setMinimumSize(920, 580);
    box.resize(1140, 700);
    auto* layout = new QVBoxLayout(&box);
    auto* top = new QHBoxLayout;
    layout->addLayout(top);
    auto* title = new QLabel("OFFLINE   ·   VRF1    /    " + QFileInfo(path).fileName());
    title->setTextFormat(Qt::PlainText);
    title->setStyleSheet("color:#ffc45a;font-weight:600");
    top->addWidget(title);
    top->addStretch();
    top->addWidget(new QLabel("IQ-Eingangsrate"));
    auto* rate = new QDoubleSpinBox;
    rate->setRange(.001, 61.44);
    rate->setDecimals(4);
    rate->setValue(8);
    rate->setSuffix(" MS/s");
    top->addWidget(rate);
    auto* graph = new SpectrumDisplay;
    graph->spectrumOnly = true;
    layout->addWidget(graph, 1);
    auto* detail = new QLabel;
    auto* slider = new QSlider(Qt::Horizontal);
    slider->setRange(0, count - 1);
    layout->addWidget(detail);
    layout->addWidget(slider);
    auto* status = new QLabel("Basisband relativ zu 0 MHz  ·  Rate manuell wählen  ·  ← / → Paket wechseln");
    layout->addWidget(status);
    bool valid = false;
    auto read = [&] {
        graph->clearTrace();
        valid = false;
        try {
            const int pos = slider->value();
            if (!file.seek(qint64(pos) * vrf::packetBytes))
                throw std::runtime_error("Dateiposition");
            auto bytes = file.read(vrf::packetBytes);
            auto p = vrf::Decoder::decode(
                {reinterpret_cast<const uint8_t*>(bytes.constData()), size_t(bytes.size())});
            Frame frame;
            frame.settings.size = vrf::bins;
            frame.settings.rate = 1e6 * rate->value() / p.divisor;
            frame.low = -frame.settings.rate / 2;
            frame.high = -frame.low;
            frame.db = p.decibels();
            graph->showFrame(frame);
            detail->setText(QString("Paket %1 / %2     |     Seq %3     |     Ticks %4     |     Verworfen %5"
                                    "     |     %6 × 1024     |     %7     |     Dezimation %8")
                                .arg(pos + 1)
                                .arg(count)
                                .arg(p.sequence)
                                .arg(p.ticks)
                                .arg(p.dropped)
                                .arg(p.frames)
                                .arg(p.rectangular ? "Rechteck" : "Hann")
                                .arg(p.divisor));
            valid = true;
        } catch (const std::exception& e) {
            graph->notice = "Paket ungültig";
            detail->setText(QString::fromUtf8(e.what()));
        }
    };
    QObject::connect(slider, &QSlider::valueChanged, read);
    QObject::connect(rate, &QDoubleSpinBox::valueChanged, read);
    read();
    slider->setFocus();
    if (preview) {
        box.setAttribute(Qt::WA_DontShowOnScreen);
        QTimer::singleShot(150, &box, [&] {
            bool ok = valid && box.grab().save(QCoreApplication::applicationDirPath() + "/rtl.png");
            for (int i = 1; i < count && ok; ++i) {
                slider->setValue(i);
                ok = valid;
            }
            box.done(ok ? 0 : 1);
        });
    }
    int result = toolPage(box, "VRF1");
    return preview ? result : 0;
}
