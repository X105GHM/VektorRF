#include "vna.h"
#include <QPainter>
#include <QPainterPath>
#include <QMouseEvent>
#include <algorithm>
#include <numbers>

using namespace vna;
namespace {
const QColor gold("#ffcd54"), cyan("#56e2e8"), grid("#26394c"), muted("#a6bfd3");
QString number(double x) {
    return std::isfinite(x) ? QString::number(x, 'g', 6) : "—";
}
} // namespace

void VnaPlot::mousePressEvent(QMouseEvent* e) {
    double best = 1e12;
    int pos = -1;
    for (int i = 0; i < int(positions.size()); ++i) {
        auto d = positions[i] - e->position();
        double distance = view == Smith || view == Polar ? QPointF::dotProduct(d, d) : std::abs(d.x());
        if (distance < best) {
            best = distance;
            pos = i;
        }
    }
    if (pos >= 0 && select)
        select(pos);
}

void VnaPlot::mouseMoveEvent(QMouseEvent* e) {
    if (e->buttons() & Qt::LeftButton)
        mousePressEvent(e);
}

void VnaPlot::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), QColor("#0a111b"));
    positions.clear();
    auto label = [&](QRectF r, QString text, QColor color = muted, int flags = Qt::AlignCenter) {
        p.setPen(color);
        p.drawText(r, flags, text);
    };
    if (!notice.isEmpty() || curve.empty()) {
        label(rect().adjusted(30, 0, -30, 0), notice, muted, Qt::AlignCenter | Qt::TextWordWrap);
        return;
    }
    positions.resize(curve.size(), QPointF(NAN, NAN));
    auto line = [&](const std::vector<QPointF>& points, QColor color) {
        p.setPen(QPen(color, 1.8));
        QPointF prev(NAN, NAN);
        for (auto pt : points) {
            if (std::isfinite(pt.y())) {
                if (std::isfinite(prev.y()))
                    p.drawLine(prev, pt);
                else
                    p.drawPoint(pt);
            }
            prev = pt;
        }
        if (std::isfinite(points[index].y())) {
            p.setBrush(color);
            p.drawEllipse(points[index], 4.5, 4.5);
            p.setBrush(Qt::NoBrush);
        }
    };
    const auto& cursor = curve[index];
    const int w = width(), h = height();
    if (view == Smith || view == Polar) {
        const double radius = std::min(w - 100, h - 120) * .5;
        QPointF center(w * .5, h * .5);
        double scale = 1;
        if (view == Polar)
            for (auto& pt : curve)
                if (pt.valid)
                    scale = std::max(scale, std::abs(pt.s));
        auto map = [&](C s) { return center + QPointF(s.real(), -s.imag()) * (radius / scale); };
        p.setPen(QPen(QColor("#527086"), 1.4));
        p.drawEllipse(center, radius, radius);
        p.drawLine(map(-scale), map(scale));
        p.setPen(grid);
        if (view == Smith) {
            QPainterPath clip;
            clip.addEllipse(center, radius, radius);
            p.save();
            p.setClipPath(clip);
            for (double r : {.2, .5, 1., 2., 5.}) {
                p.drawEllipse(map(r / (1 + r)), radius / (1 + r), radius / (1 + r));
                for (double x : {r, -r})
                    p.drawEllipse(map(C(1, 1 / x)), radius / r, radius / r);
            }
            p.restore();
            for (double r : {.0, .2, .5, 1., 2., 5.}) {
                auto pos = map((r - 1) / (r + 1));
                label({pos.x() - 20, pos.y() + 3, 40, 20}, number(r * 50));
            }
            for (double x : {.5, 1., 2., -.5, -1., -2.}) {
                auto pos = map((C(0, x) - 1.) / (C(0, x) + 1.));
                auto q = center + (pos - center) * 1.1;
                label({q.x() - 31, q.y() - 12, 62, 24}, (x < 0 ? "−j" : "+j") + number(std::abs(x) * 50));
            }
        } else {
            for (int k = 1; k < 5; ++k)
                p.drawEllipse(center, radius * k / 5, radius * k / 5);
            for (int k = 0; k < 12; ++k) {
                C z = std::polar(scale, k * std::numbers::pi / 6);
                p.setPen(grid);
                p.drawLine(center, map(z));
                auto q = map(z * 1.1);
                label({q.x() - 27, q.y() - 11, 54, 22}, QString::number(k > 6 ? k * 30 - 360 : k * 30) + "°");
            }
        }
        for (size_t i = 0; i < curve.size(); ++i)
            if (curve[i].valid)
                positions[i] = map(curve[i].s);
        line(positions, gold);
        label({12, 0, double(w) - 24, 25},
              view == Smith ? "Smith   /   50 Ω" : "Polar   /   Radius " + number(scale), cyan,
              Qt::AlignVCenter | Qt::AlignLeft);
        QString value;
        if (view == Smith) {
            if (auto z = cursor.impedance())
                value = "Z   " + number(z->real()) + "   " + (z->imag() < 0 ? "−" : "+") + " j" +
                        number(std::abs(z->imag())) + " Ω";
        } else if (cursor.valid)
            value = "|S|   " + number(std::abs(cursor.s)) + "    ∠ " + number(cursor.scalar(Phase)) + "°";
        label({0., h - 32., double(w), 28}, value, gold);
        return;
    }
    const QStringList names = {"Betrag   /   dB",
                               "Betrag   /   linear",
                               "Phase   /   °",
                               "Phase entfaltet   /   °",
                               "Gruppenlaufzeit   /   ns",
                               "",
                               "",
                               "Realteil",
                               "Imaginärteil",
                               "VSWR",
                               "Rückflussdämpfung   /   dB",
                               "Einfügedämpfung   /   dB",
                               "Impedanz   /   Ω"};
    auto panel = [&](QRectF area, View kind, QColor color, bool bottom, bool imaginary) {
        auto yValue = [&](const Point& v) {
            if (!imaginary)
                return v.scalar(kind);
            auto z = v.impedance();
            return z ? z->imag() : double(NAN);
        };
        double lo = INFINITY, hi = -INFINITY;
        for (const auto& pt : curve) {
            double value = yValue(pt);
            if (std::isfinite(value)) {
                lo = std::min(lo, value);
                hi = std::max(hi, value);
            }
        }
        QString name =
            kind == Impedance ? (imaginary ? "Reaktanz   /   Ω" : "Widerstand   /   Ω") : names[int(kind)];
        label({area.left(), area.top() - 34, area.width(), 26}, name, color,
              Qt::AlignLeft | Qt::AlignVCenter);
        label({area.left(), area.top() - 34, area.width(), 26}, "M1    " + number(yValue(cursor)), color,
              Qt::AlignRight | Qt::AlignVCenter);
        if (!std::isfinite(lo)) {
            label(area, "Keine gültigen Punkte");
            return;
        }
        double padding = std::max((hi - lo) * .12, kind == Log ? .2 : .001);
        lo -= padding;
        hi += padding;
        if (kind == Phase) {
            lo = -180;
            hi = 180;
        }
        for (int i = 0; i <= 6; ++i) {
            double x = area.left() + i * area.width() / 6;
            p.setPen(grid);
            p.drawLine(QPointF(x, area.top()), QPointF(x, area.bottom()));
            if (bottom) {
                double mhz = std::lerp(curve.front().hz, curve.back().hz, i / 6.) / 1e6;
                label({x - 47, area.bottom() + 6, 94, 18}, QString::number(mhz, 'f', 3));
            }
        }
        for (int i = 0; i <= 4; ++i) {
            double y = area.top() + i * area.height() / 4;
            p.setPen(grid);
            p.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
            label({0, y - 11, area.left() - 9, 22}, QString::number(std::lerp(hi, lo, i / 4.), 'g', 5), muted,
                  Qt::AlignRight | Qt::AlignVCenter);
        }
        std::vector<QPointF> series(curve.size());
        for (size_t i = 0; i < curve.size(); ++i) {
            double x = area.left() + i * area.width() / (curve.size() - 1);
            double y = area.bottom() - area.height() * (yValue(curve[i]) - lo) / (hi - lo);
            series[i] = {x, y};
            positions[i] = {x, 0};
        }
        p.setPen(QPen(QColor("#76a1b9"), 1, Qt::DashLine));
        double x = series[index].x();
        p.drawLine(QPointF(x, area.top()), QPointF(x, area.bottom()));
        line(series, color);
    };
    double block = (h - 142) * .5;
    panel({82, 42, w - 135., block}, view, gold, false, false);
    View second = view == Impedance ? Impedance : (view == Phase || view == Unwrapped ? Log : Unwrapped);
    panel({82, block + 92, w - 135., block}, second, cyan, true, view == Impedance);
    label({0., h - 23., double(w), 20}, "Frequenz   /   MHz");
}
