#pragma once
#include "vna/network.h"
#include <QWidget>
#include <functional>

class VnaPlot final : public QWidget
{
public:
    vna::Curve curve;
    vna::View view = vna::Log;
    int index = 0;
    QString notice;
    std::function<void(int)> select;

    explicit VnaPlot(QWidget* parent = nullptr) : QWidget(parent)
    {
        setCursor(Qt::CrossCursor);
    }

    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;

private:
    std::vector<QPointF> positions;
};

int networkAnalyzer(QWidget* parent, bool simulation, bool preview);
