#pragma once
#include <QDialog>
#include <functional>

// Measurement pages keep their UI and inspection data while another tab owns RX.
class MeasurementPage : public QDialog
{
public:
    explicit MeasurementPage(QWidget* parent) : QDialog(parent)
    {
        if (parent)
            setWindowFlags(Qt::Widget);
    }

    std::function<void()> suspend;

protected:
    void reject() override
    {
        if (isWindow())
            QDialog::reject();
    }
};

MeasurementPage* makeVnaPage(QWidget* parent);
MeasurementPage* makeProtocolPage(QWidget* parent);
MeasurementPage* makePulsePage(QWidget* parent);
int toolPage(QDialog& page, QString name);
