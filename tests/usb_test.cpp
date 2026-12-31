#include "gui/usb.h"
#include "gui/display.h"
#include <QApplication>
#include <QComboBox>
#include <QCheckBox>
#include <QDialog>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QTimer>
#include <iostream>

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    Frame f;
    f.elapsed = 3;
    f.processed = 24000000;
    if (!rx::clean(f, 8e6, 3) || rx::clean(f, 8e6, 10) || rx::clean(f, 16e6, 3))
        return 1;
    f.missing = 1;
    if (rx::clean(f, 8e6, 3))
        return 2;
    f.missing = 0;
    f.overflows = 1;
    if (rx::clean(f, 8e6, 3))
        return 3;
    f.overflows = 0;
    f.processed = 23000000;
    if (rx::clean(f, 8e6, 3))
        return 4;
    f.processed = 24000000;
    f.settings.simulation = true;
    if (rx::clean(f, 8e6, 3))
        return 5;

    int profile = 0, rate = 2;
    const bool hardware = app.arguments().contains("--hardware");
    const bool scan = app.arguments().contains("--all");
    Worker worker;
    SpectrumDisplay display;
    bool passed = false;
    QTimer poll;
    QTimer::singleShot(100, &app,
        [&]
        {
            QWidget* box = QApplication::activeModalWidget();
            if (!box)
                return;
            auto get = [&](QString name)
            {
                return box->findChild<QComboBox*>(name);
            };
            get("profile")->setCurrentIndex(scan && !app.arguments().contains("--sc8") ? 0 : 3);
            get("duration")->setCurrentIndex(0);
            get("scope")->setCurrentIndex(scan ? 0 : 1);
            get("rate")->setCurrentText(rx::name(20));
            box->findChild<QCheckBox*>()->setChecked(app.arguments().contains("--confirm"));
            auto* accept = box->findChild<QPushButton*>("live");
            if (!hardware)
            {
                passed = true;
                accept->click();
                return;
            }
            box->findChild<QPushButton*>("start")->click();
            QObject::connect(&poll, &QTimer::timeout,
                [&, box, accept]
                {
                    if (!accept->isEnabled())
                        return;
                    poll.stop();
                    auto* table = box->findChild<QTableWidget*>();
                    QString highest;
                    for (int i = 0; i < table->rowCount(); ++i)
                    {
                        for (int j = 0; j < 6; ++j)
                            std::cout << table->item(i, j)->text().toStdString() << " ";
                        std::cout << std::endl;
                        if (table->item(i, 5)->text() == "OK")
                            highest = table->item(i, 0)->text();
                    }
                    passed = !highest.isEmpty() && box->findChild<QComboBox*>("rate")->currentText() == highest + " MS/s";
                    std::cout << box->findChild<QLabel*>("message")->text().toStdString() << std::endl;
                    box->grab().save(QCoreApplication::applicationDirPath() + "/usb.png");
                    accept->click();
                });
            poll.start(100);
        });
    QTimer::singleShot(hardware ? 600000 : 5000, &app,
        [&]
        {
            if (auto* box = QApplication::activeModalWidget())
                box->close();
        });
    if (!usbSettings(nullptr, worker, &display, Settings{}, profile, rate) || !passed)
        return 6;
    if (!scan && (profile != 3 || rx::rates[rate] != 20))
        return 7;
    return 0;
}
