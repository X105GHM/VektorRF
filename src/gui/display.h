#pragma once
#include "spectrum/worker.h"
#include <QWidget>
#include <QTimer>
#include <QImage>
#include <array>
#include <functional>

class SpectrumDisplay : public QWidget
{
public:
    SpectrumDisplay();
    void showFrame(const Frame& frame);
    void clearTrace();
    void trackPeak();

    void clearSecond()
    {
        second = -1;
        canvas->update();
    }

    void setReference(int level);
    int suggestedReference() const;
    void beginZoom(double center, double span);
    void cancelZoom();
    double markerHz() const;
    bool hold = false;
    bool spectrumOnly = false;
    bool waterfallVisible = true;
    QString notice;
    std::function<void(double)> tune;
    std::function<void(double, double)> zoom;

    QWidget* viewport() const
    {
        return canvas;
    }

    void draw(QPainter* painter);

protected:
    void mousePressEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void leaveEvent(QEvent*) override;

private:
    QWidget* canvas;
    Frame frame;
    Trace peaks;
    QRect plot;
    static constexpr int capacity = 1024;
    int visibleRows = 180;
    int stored = 0, offset = 0;
    // Keep every historical peak as a float, upload only visible tiles.
    static constexpr int pixels = 1536, tileRows = 16, tiles = 16;
    std::array<Trace, capacity> history;
    std::array<QImage, tiles> images;
    std::array<int, tiles * tileRows> rendered{};
    void drawHistory(QPainter*, int first, int count);
    QTimer wheelTimer;
    double zoomCenter = 0, zoomSpan = 0;
    int wheelDelta = 0;
    bool retuning = false;
    QImage density;
    QRect falls;
    QPoint cursorPos{-1, -1};
    std::array<double, capacity> times{};
    int row = 0, marker = -1, second = -1, reference = 0;
    bool tracking = true;
    void updateMarker();
    int bin(int x) const;
    double binHz(int index) const;
};
