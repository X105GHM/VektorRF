#include "display.h"
#include <QApplication>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QOpenGLWidget>
#include <QPainter>
#include <QPainterPath>
#include <QVBoxLayout>
#include <algorithm>

namespace
{
    class GpuCanvas final : public QOpenGLWidget
    {
        SpectrumDisplay* display;

    public:
        explicit GpuCanvas(SpectrumDisplay* host) : QOpenGLWidget(host), display(host)
        {
        }

        void paintGL() override
        {
            QPainter painter(this);
            display->draw(&painter);
        }
    };

    class CpuCanvas final : public QWidget
    {
        SpectrumDisplay* display;

    public:
        explicit CpuCanvas(SpectrumDisplay* host) : QWidget(host), display(host)
        {
        }

        void paintEvent(QPaintEvent*) override
        {
            QPainter painter(this);
            display->draw(&painter);
        }
    };

    const QColor bg("#101112"), grid("#474b4d"), text("#d9dee3"), cyan("#47f6ff"), gold("#ffef12");

    QRgb heat(float level)
    {
        static const std::array<QColor, 7> colors{QColor("#101112"), QColor("#112445"), QColor("#20579f"), QColor("#12bccd"),
            QColor("#76e6b6"), QColor("#ffd04c"), QColor("#ff684a")};
        const float x = std::clamp(level, 0.f, .99999f) * 6;
        int i = int(x);
        auto a = colors[i], b = colors[i + 1];
        return qRgb(int(std::lerp(a.red(), b.red(), x - i)), int(std::lerp(a.green(), b.green(), x - i)),
            int(std::lerp(a.blue(), b.blue(), x - i)));
    }
} // namespace

SpectrumDisplay::SpectrumDisplay()
{
    if (QApplication::platformName() != "offscreen" && !qEnvironmentVariableIsSet("VECTORRF_CPU"))
        canvas = new GpuCanvas(this);
    else
        canvas = new CpuCanvas(this);
    canvas->setAttribute(Qt::WA_TransparentForMouseEvents);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(canvas);
    setCursor(Qt::CrossCursor);
    setMouseTracking(true);
    wheelTimer.setSingleShot(true);
    wheelTimer.setInterval(45);
    connect(&wheelTimer, &QTimer::timeout, this,
        [this]
        {
            if (zoom)
                zoom(zoomCenter, zoomSpan);
        });
    clearTrace();
}

void SpectrumDisplay::clearTrace()
{
    cancelZoom();
    frame = {};
    marker = -1;
    second = -1;
    peaks.clear();
    density = {};
    row = 0;
    stored = offset = 0;
    times.fill(-1);
    falls = {};
    rendered.fill(-1);
    viewport()->update();
}

void SpectrumDisplay::beginZoom(double center, double span)
{
    wheelTimer.stop();
    zoomCenter = center;
    zoomSpan = span;
    retuning = !frame.db.empty();
    viewport()->update();
}

void SpectrumDisplay::cancelZoom()
{
    wheelTimer.stop();
    wheelDelta = 0;
    if (retuning)
        viewport()->update();
    retuning = false;
}

int SpectrumDisplay::suggestedReference() const
{
    // At least 10 dB of headroom above the strongest visible trace.
    float maximum = -160;
    for (float db : frame.db)
        if (std::isfinite(db))
            maximum = std::max(maximum, db);
    if (hold)
        for (float db : peaks)
            if (std::isfinite(db))
                maximum = std::max(maximum, db);
    return std::clamp(int(std::ceil(maximum / 10)) * 10 + 10, -50, 0);
}

void SpectrumDisplay::setReference(int level)
{
    if (reference == level)
        return;
    reference = level;
    rendered.fill(-1);
    viewport()->update();
}

void SpectrumDisplay::trackPeak()
{
    tracking = true;
    updateMarker();
    viewport()->update();
}

void SpectrumDisplay::updateMarker()
{
    if (!tracking)
        return;
    marker = -1;
    for (int i = 0; i < int(frame.db.size()); ++i)
        if (std::isfinite(frame.db[i]) && (marker < 0 || frame.db[i] > frame.db[marker]))
            marker = i;
}

double SpectrumDisplay::markerHz() const
{
    return marker < 0 ? 0 : binHz(marker);
}

double SpectrumDisplay::binHz(int index) const
{
    return frame.low + (index + (frame.settings.sweep ? .5 : 0)) * (frame.high - frame.low) / frame.db.size();
}

void SpectrumDisplay::showFrame(const Frame& f)
{
    // A second wheel burst may already be queued when the first reply arrives.
    const bool queued = wheelTimer.isActive();
    if (retuning || frame.settings.sweep != f.settings.sweep || frame.db.size() != f.db.size() || frame.low != f.low ||
        frame.high != f.high)
        clearTrace();
    if (frame.overflows != f.overflows || frame.missing != f.missing || frame.clockErrors != f.clockErrors)
        clearTrace();
    if (queued && !wheelTimer.isActive())
        wheelTimer.start();
    frame = f;
    if (f.analysis.density.size() == sa::columns * sa::levels)
    {
        if (density.isNull())
            density = QImage(sa::columns, sa::levels, QImage::Format_RGB32);
        for (int y = 0; y < sa::levels; ++y)
        {
            auto line = reinterpret_cast<QRgb*>(density.scanLine(y));
            for (int x = 0; x < sa::columns; ++x)
            {
                float fraction = f.analysis.density[y * sa::columns + x];
                line[x] = fraction > 0 ? heat(.13f + .87f * std::sqrt(fraction)) : bg.rgb();
            }
        }
    }
    else
        density = {};
    if (marker >= 0 && !std::isfinite(frame.db[marker]))
        tracking = true;
    if (second >= 0 && !std::isfinite(frame.db[second]))
        second = -1;
    if (!hold)
        peaks.clear();
    else if (peaks.size() != f.db.size())
        peaks = f.db;
    else
        for (size_t i = 0; i < peaks.size(); ++i)
            peaks[i] = std::fmax(peaks[i], f.db[i]);
    updateMarker();
    const bool scanLine = f.settings.repeatSweep && f.progress == f.steps;
    if ((!f.settings.sweep || scanLine) && !f.db.empty())
    {
        row = (row + capacity - 1) % capacity;
        const auto& c = f.settings.view.radio;
        const int group = f.settings.view.points ? f.settings.size * c.groups() * (c.decimate ? 2 : 1) : f.settings.size;
        visibleRows = f.settings.view.points ? std::clamp(int(10 / c.packetSeconds()), 6, 180) : 180;
        if (scanLine)
            visibleRows = std::clamp(int(10 * f.pass / std::max(.001, f.elapsed)), 3, 180);
        times[row] = scanLine           ? f.elapsed
                     : f.analysis.event ? (f.analysis.hitSample + group) / f.settings.rate
                                        : f.processed / f.settings.rate;
        stored = std::min(capacity, stored + 1);
        while (stored > 1 && times[row] - times[(row + stored - 1) % capacity] > 30)
            --stored;
        if (offset > 0)
            offset = std::min(offset + 1, std::max(0, stored - visibleRows));
        auto& line = history[row];
        if (f.db.size() <= pixels)
            line = f.db;
        else
        {
            line.resize(pixels);
            for (int i = 0; i < pixels; ++i)
            {
                auto from = f.db.begin() + i * f.db.size() / pixels;
                auto to = f.db.begin() + (i + 1) * f.db.size() / pixels;
                line[i] = *std::max_element(from, to);
            }
        }
        rendered[row % rendered.size()] = -1;
    }
    viewport()->update();
}

void SpectrumDisplay::drawHistory(QPainter* painter, int first, int count)
{
    // Never re-upload the entire 30 s history for a single new line.
    static_assert(tiles * tileRows >= 180 && capacity % (tiles * tileRows) == 0);
    for (int i = 0; i < count;)
    {
        int start = (first + i) % capacity;
        auto& tile = images[(start / tileRows) % tiles];
        if (tile.isNull())
            tile = QImage(pixels, tileRows, QImage::Format_RGB32);
        int n = std::min(count - i, tileRows - start % tileRows);
        for (int j = start; j < start + n; ++j)
        {
            auto& tag = rendered[j % rendered.size()];
            if (tag == j)
                continue;
            tag = j;
            const auto& line = history[j];
            auto* dst = reinterpret_cast<QRgb*>(tile.scanLine(j % tileRows));
            for (int x = 0; x < pixels; ++x)
                dst[x] = heat((line[x * line.size() / pixels] - reference + 100) / 85);
        }
        int y = i * falls.height() / visibleRows;
        int bottom = (i + n) * falls.height() / visibleRows;
        painter->drawImage(QRect(falls.left(), falls.top() + y, falls.width(), bottom - y), tile, QRect(0, start % tileRows, pixels, n));
        i += n;
    }
}

namespace
{
    int displayPeak(const Trace& db, int x, int width)
    {
        const auto from = size_t(x) * db.size() / width;
        const auto to = std::max(from + 1, size_t(x + 1) * db.size() / width);
        size_t i = from;
        for (size_t j = from + 1; j < to; j++)
            if (!std::isfinite(db[i]) || db[j] > db[i])
                i = j;
        return int(i);
    }
} // namespace

int SpectrumDisplay::bin(int x) const
{
    int column = std::clamp(x - plot.left(), 0, plot.width() - 1);
    if (!frame.settings.sweep && int(frame.db.size()) < plot.width())
        return std::min(int(frame.db.size()) - 1, qRound(double(column) * frame.db.size() / plot.width()));
    return displayPeak(frame.db, column, plot.width());
}

void SpectrumDisplay::mousePressEvent(QMouseEvent* e)
{
    if (retuning)
        return;
    if (falls.contains(e->pos()))
    {
        offset = 0;
        viewport()->update();
        return;
    }
    if (!frame.db.empty() && plot.contains(e->pos()))
    {
        int i = bin(e->pos().x());
        if (!std::isfinite(frame.db[i]))
            return;
        if (e->button() == Qt::RightButton)
        {
            second = second == i ? -1 : i;
        }
        else if (e->button() == Qt::LeftButton)
        {
            marker = i;
            tracking = false;
        }
        viewport()->update();
    }
}

void SpectrumDisplay::mouseDoubleClickEvent(QMouseEvent* e)
{
    if (!retuning && e->button() == Qt::LeftButton && !frame.db.empty() && plot.contains(e->pos()) && tune)
    {
        mousePressEvent(e);
        if (marker >= 0 && std::isfinite(frame.db[bin(e->pos().x())]))
            tune(markerHz());
    }
}

void SpectrumDisplay::mouseMoveEvent(QMouseEvent* e)
{
    if (cursorPos == e->pos())
        return;
    bool redraw = plot.contains(cursorPos) || plot.contains(e->pos()) || falls.contains(cursorPos) || falls.contains(e->pos());
    cursorPos = e->pos();
    if (redraw)
        viewport()->update();
}

void SpectrumDisplay::wheelEvent(QWheelEvent* e)
{
    if (zoom && !frame.db.empty() && plot.contains(e->position().toPoint()) && e->angleDelta().y())
    {
        wheelDelta += e->angleDelta().y();
        const int steps = wheelDelta / 120;
        wheelDelta %= 120;
        if (steps)
        {
            double ratio = (e->position().x() - plot.left()) / plot.width();
            if (!retuning && !wheelTimer.isActive())
            {
                zoomSpan = frame.high - frame.low;
                zoomCenter = frame.low + .5 * zoomSpan;
            }
            double span = std::clamp(std::ldexp(zoomSpan, -steps), 10., 5930e6);
            zoomCenter = std::clamp(zoomCenter + (ratio - .5) * (zoomSpan - span), 70e6 + span / 2, 6e9 - span / 2);
            zoomSpan = span;
            wheelTimer.start();
        }
        e->accept();
        return;
    }
    if (!falls.contains(e->position().toPoint()))
    {
        e->ignore();
        return;
    }
    int steps = e->angleDelta().y() / 10;
    if (!steps)
        steps = e->pixelDelta().y();
    offset = std::clamp(offset + steps, 0, std::max(0, stored - visibleRows));
    viewport()->update();
    e->accept();
}

void SpectrumDisplay::leaveEvent(QEvent*)
{
    cursorPos = {-1, -1};
    viewport()->update();
}

void SpectrumDisplay::draw(QPainter* p)
{
    p->save();
    int w = viewport()->width(), h = viewport()->height();
    p->fillRect(0, 0, w, h, bg);
    auto label = [&](QRect rect, QString s, QColor color, int size = 12, int align = Qt::AlignLeft, bool bold = false)
    {
        QFont font("Segoe UI");
        font.setPixelSize(size);
        font.setBold(bold);
        p->setFont(font);
        p->setPen(color);
        p->drawText(rect, align | Qt::AlignVCenter, s);
    };
    bool sweep = frame.settings.sweep;
    bool showFalls = (!sweep || frame.settings.repeatSweep) && !spectrumOnly && waterfallVisible;
    int chartHeight = showFalls ? int((h - 73) * .68) : h - 65;
    plot = {50, 33, w - 66, chartHeight};
    int left = plot.left(), top = plot.top(), width = plot.width(), height = plot.height();
    auto& a = frame.settings.analysis;
    const char* names[] = {"Pk+", "Pk−", "RMS", "Sample"};
    const char* modes[] = {"Clr/Wr", "Max Hold", "Min Hold", "Average"};
    auto band = [&](int y, QString title)
    {
        p->fillRect(0, y, w, 22, QColor("#254f9c"));
        p->fillRect(0, y, 26, 22, QColor("#173675"));
        label({0, y, 26, 22}, y == 0 ? "1" : "2", Qt::white, 14, Qt::AlignCenter, true);
        label({33, y, 300, 22}, title, Qt::white, 14, Qt::AlignLeft, true);
    };
    band(0, retuning               ? "Abstimmung läuft · letzte Messung"
            : sweep                ? "Frequency Sweep"
            : frame.analysis.event ? "Trigger Spectrum"
                                   : "Spectrum");
    auto traceName = spectrumOnly ? QString("1   Peak")
                     : sweep      ? QString("1   Max Peak")
                                  : QString("1   %1    %2").arg(names[int(a.detector)], modes[int(a.mode)]);
    if (!frame.db.empty() && !retuning && !spectrumOnly)
    {
        const int right = w - (hold ? 320 : 185);
        const int leftTitle = 185;
        if (right - leftTitle >= 365)
        {
            const int half = (right - leftTitle) / 2;
            auto edge = [](double f)
            {
                return QString::number(f / 1e6, 'f', 6) + " MHz";
            };
            label({leftTitle, 0, half, 22}, "Start   " + edge(frame.low), Qt::white, 13, Qt::AlignCenter);
            label({leftTitle + half, 0, half, 22}, "Stop   " + edge(frame.high), Qt::white, 13, Qt::AlignCenter);
        }
    }
    p->fillRect(w - 178, 7, 9, 9, gold);
    label({w - 161, 0, 158, 22}, traceName, Qt::white, 13);
    if (hold)
    {
        p->fillRect(w - 310, 7, 9, 9, QColor("#ae92ff"));
        label({w - 294, 0, 112, 22}, "2   Max Hold", Qt::white, 13);
    }
    falls = {};
    auto yFor = [&](float db)
    {
        return top + std::clamp((reference - db) / 100., 0., 1.) * height;
    };
    if (!density.isNull())
        p->drawImage(plot, density, QRect(0, -reference, sa::columns, 100));
    if (!sweep && !spectrumOnly && frame.analysis.channelValid && frame.high > frame.low)
    {
        p->save();
        p->setClipRect(plot);
        const double center = left + width * (.5 + a.offsetHz / (frame.high - frame.low));
        const double delta = width * .5 * a.widthHz / (frame.high - frame.low);
        p->fillRect(QRectF(center - delta, top, 2 * delta, height), QColor(77, 211, 228, 17));
        p->setPen(QPen(QColor("#3b8192"), 1, Qt::DashLine));
        for (double x : {center - delta, center + delta})
            p->drawLine(QPointF(x, top), QPointF(x, top + height));
        if (a.trigger && a.thresholdDb <= reference && a.thresholdDb >= reference - 100)
        {
            double y = yFor(float(a.thresholdDb));
            p->setPen(QPen(QColor("#ff815e"), 2));
            p->drawLine(QPointF(center - delta, y), QPointF(center + delta, y));
        }
        p->restore();
    }
    if (!sweep && frame.settings.audioWidth > 0 && frame.high > frame.low)
    {
        const auto m = frame.settings.audioMode;
        double hz = frame.settings.audioWidth;
        double shift = audio::sideband(m) ? (m == audio::Mode::LSB ? -1 : 1) * (300 + hz / 2) : 0;
        double x = left + width * (.5 + shift / (frame.high - frame.low));
        double bandWidth = std::max(2., width * hz / (frame.high - frame.low));
        p->save();
        p->setClipRect(plot);
        p->fillRect(QRectF(x - bandWidth / 2, top, bandWidth, height), QColor(71, 246, 255, 28));
        p->fillRect(QRectF(x - bandWidth / 2, top, bandWidth, 3), cyan);
        p->restore();
    }
    constexpr int divisions = 10;
    for (int i = 0; i <= 10; i++)
    {
        int x = left + width * i / divisions;
        int y = top + height * i / 10;
        p->setPen(i == 0 || i == 10 ? QColor("#888d90") : grid);
        p->drawLine(x, top, x, top + height);
        p->drawLine(left, y, left + width, y);
        label({0, y - 9, left - 6, 18}, QString::number(reference - 10 * i), text, 13, Qt::AlignRight);
    }
    p->setPen(QColor("#92979a"));
    std::array<QLine, 270> ticks;
    int t = 0;
    for (int i = 1; i < 100; i++)
    {
        if (i % 10 == 0)
            continue;
        int x = left + width * i / 100;
        int y = top + height * i / 100;
        int length = i % 5 ? 2 : 4;
        ticks[t++] = {x, top + height - length, x, top + height};
        ticks[t++] = {left, y, left + length, y};
        ticks[t++] = {left + width - length, y, left + width, y};
    }
    p->drawLines(ticks.data(), t);
    label({0, top + height + 6, left - 6, 20}, "dBFS", text, 12, Qt::AlignRight);
    if (!frame.db.empty())
    {
        auto hz = [](double f)
        {
            if (f >= 1e9)
                return QString::number(f / 1e9, 'g', 10) + " GHz";
            if (f >= 1e6)
                return QString::number(f / 1e6, 'g', 10) + " MHz";
            if (f >= 1e3)
                return QString::number(f / 1e3, 'g', 8) + " kHz";
            return QString::number(f, 'g', 6) + " Hz";
        };
        double span = frame.high - frame.low;
        int y = top + height + 5;
        label({left, y, width / 3, 22}, "Center  " + hz(frame.low + .5 * span), Qt::white, 14, Qt::AlignLeft, true);
        label({left + width / 3 - 74, y, 148, 22}, QString::number(frame.db.size()) + " pts", text, 13, Qt::AlignCenter);
        label({left + width * 3 / 5 - 95, y, 190, 22}, hz(span / 10) + " / div", text, 13, Qt::AlignCenter);
        label({left + width * 2 / 3, y, width / 3, 22}, "Span  " + hz(span), Qt::white, 14, Qt::AlignRight, true);
    }
    auto xFor = [&](int i)
    {
        return left + (i + (sweep ? .5 : 0)) * width / frame.db.size();
    };
    if (!frame.db.empty())
    {
        auto trace = [&](const Trace& db, QColor color)
        {
            QPainterPath path;
            bool line = false;
            int columns = std::min(width, int(db.size()));
            path.reserve(columns + 1);
            for (int x = 0; x < columns; ++x)
            {
                int i = displayPeak(db, x, columns);
                if (!std::isfinite(db[i]))
                {
                    line = false;
                    continue;
                }
                QPointF point(xFor(i), yFor(db[i]));
                if (line)
                    path.lineTo(point);
                else
                    path.moveTo(point);
                line = true;
            }
            p->setPen(QPen(color, 1.0));
            p->drawPath(path);
        };
        p->setRenderHint(QPainter::Antialiasing);
        if (hold)
            trace(peaks.empty() ? frame.db : peaks, QColor("#ae92ff"));
        trace(frame.db, gold);
        if (marker >= 0)
        {
            double x = xFor(marker), y = yFor(frame.db[marker]);
            auto flag = [&](double px, double py, QString number, QColor ink)
            {
                p->setPen(QPen(ink, 1));
                p->setBrush(ink);
                bool up = py < top + 32;
                int dir = up ? 1 : -1;
                p->drawPolygon(QPolygonF{{px - 5, py + dir * 10}, {px + 5, py + dir * 10}, {px, py + dir * 2}});
                label({int(px) - 12, int(py) + dir * 20 - 10, 24, 20}, number, ink, 14, Qt::AlignCenter, true);
            };
            flag(x, y, "1", cyan);
            int readoutX = left + width - 303;
            auto readout = [&](int row, QString key, double hz, double db, QString unit, QColor ink)
            {
                int r = top + 5 + row * 21;
                p->fillRect(readoutX - 4, r, 295, 21, QColor(16, 17, 18, 215));
                label({readoutX, r, 54, 21}, key, ink, 14, Qt::AlignLeft, true);
                label({readoutX + 49, r, 134, 21},
                    QString::number(hz / 1e6, 'f', (frame.high - frame.low) / frame.db.size() >= 10000 ? 3 : 6) + " MHz", ink, 14,
                    Qt::AlignRight, true);
                label({readoutX + 186, r, 100, 21}, QString::number(db, 'f', 2) + " " + unit, ink, 14, Qt::AlignRight, true);
            };
            readout(0, tracking ? "M1 PK" : "M1", markerHz(), frame.db[marker], "dBFS", cyan);
            if (second >= 0)
            {
                double x2 = xFor(second), y2 = yFor(frame.db[second]);
                QColor pink("#ff9aaf");
                flag(x2, y2, "2", pink);
                double delta = (second - marker) * (frame.high - frame.low) / frame.db.size();
                readout(1, "M2", markerHz() + delta, frame.db[second], "dBFS", pink);
                readout(2, "Δ2–1", delta, frame.db[second] - frame.db[marker], "dB", pink);
            }
        }
        if (!retuning && plot.contains(cursorPos))
        {
            const int i = bin(cursorPos.x());
            const float db = frame.db[i];
            if (std::isfinite(db))
            {
                const int x = qRound(xFor(i)), y = qRound(yFor(db));
                p->save();
                p->setClipRect(plot);
                p->setRenderHint(QPainter::Antialiasing, false);
                p->setPen(QPen(QColor(193, 225, 249, 155), 1, Qt::DashLine));
                p->drawLine(x, plot.top(), x, plot.bottom());
                p->drawLine(plot.left(), y, plot.right(), y);
                p->setRenderHint(QPainter::Antialiasing);
                p->setPen(QPen(Qt::white, 1.5));
                p->setBrush(bg);
                p->drawEllipse(QPoint(x, y), 4, 4);
                const int boxWidth = 208;
                // Follow the pointer, never the instantaneous amplitude.
                const int bx = cursorPos.x() + boxWidth + 14 <= plot.right() ? cursorPos.x() + 12 : cursorPos.x() - boxWidth - 12;
                const int by = cursorPos.y() + 60 <= plot.bottom() ? cursorPos.y() + 12 : cursorPos.y() - 58;
                QRect box(bx, by, boxWidth, 46);
                p->fillRect(box, QColor(11, 24, 34, 241));
                p->setPen(QColor("#819dae"));
                p->drawRect(box);
                label({bx + 9, by + 2, 190, 20}, QString::number(binHz(i) / 1e6, 'f', 6) + " MHz", Qt::white, 14, Qt::AlignLeft, true);
                label({bx + 9, by + 23, 190, 20}, QString::number(db, 'f', 2) + " dBFS", gold, 14, Qt::AlignLeft, true);
                p->restore();
            }
        }
    }
    else
        label(plot, notice, text, 17, Qt::AlignCenter);
    if (showFalls && w >= 120 && h >= 180)
    {
        int y = top + height + 53, rows = capacity;
        band(y - 22, "Spectrogram");
        int first = (row + offset) % rows;
        int available = std::min(visibleRows, stored - offset);
        auto age = [&](int i)
        {
            return times[row] - times[(first + i) % rows];
        };
        label({150, y - 22, w - 475, 22},
            offset ? QString("−%1 s    ·    Klick für Live").arg(age(0), 0, 'f', 2)
                   : QString("Mausrad für Verlauf    ·    %1 s").arg(stored ? age(stored - 1) : 0, 0, 'f', 1),
            Qt::white, 12);
        int x = left + width - 165;
        x -= 36;
        static const QImage legend = []
        {
            QImage strip(165, 1, QImage::Format_RGB32);
            for (int i = 0; i < 165; ++i)
                strip.setPixel(i, 0, heat(i / 165.f));
            return strip;
        }();
        p->drawImage(QRect(x, y - 16, 165, 10), legend);
        label({x - 98, y - 22, 90, 22}, QString::number(reference - 100) + " dBFS", Qt::white, 12, Qt::AlignRight);
        label({x + 168, y - 22, 48, 22}, QString::number(reference - 15), Qt::white, 12);
        int bottom = h - 2;
        falls = {left, y, width, bottom - y};
        drawHistory(p, first, available);
        auto lineY = [&](int i)
        {
            return y + (bottom - y) * i / visibleRows;
        };
        for (int i = 0; i < available; i += std::max(1, visibleRows / 4))
            label({0, lineY(i), left - 5, 17}, QString("−%1 s").arg(age(i), 0, 'f', 1), text, 11, Qt::AlignRight);
        if (stored > visibleRows)
        {
            p->fillRect(w - 10, y, 6, bottom - y, QColor("#34393c"));
            p->fillRect(w - 10, y + offset * (bottom - y) / stored, 6, visibleRows * (bottom - y) / stored, cyan);
        }
        if (falls.contains(cursorPos) && cursorPos.y() < lineY(available))
        {
            double hz = frame.low + (cursorPos.x() - left) * (frame.high - frame.low) / width;
            int pos = (first + (cursorPos.y() - y) * visibleRows / (bottom - y)) % rows;
            if (times[pos] >= 0)
            {
                p->setPen(QPen(cyan, 1, Qt::DashLine));
                p->drawLine(left, cursorPos.y(), left + width, cursorPos.y());
                p->drawLine(cursorPos.x(), y, cursorPos.x(), bottom);
                const auto& levels = history[pos];
                int column = (cursorPos.x() - left) * pixels / width;
                float db = levels[column * levels.size() / pixels];
                QString readout = QString("%1 MHz    %2 dBFS    −%3 ms")
                                      .arg(hz / 1e6, 0, 'f', 6)
                                      .arg(db, 0, 'f', 2)
                                      .arg((times[row] - times[pos]) * 1e3, 0, 'f', 1);
                p->fillRect(148, y - 22, w - 474, 22, QColor("#254f9c"));
                label({150, y - 22, w - 475, 22}, readout, Qt::white, 13);
            }
        }
    }
    p->restore();
}
