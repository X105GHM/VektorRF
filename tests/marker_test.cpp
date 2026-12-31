#include "gui/display.h"
#include <QApplication>
#include <QMouseEvent>
#include <QEventLoop>
#include <limits>

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    SpectrumDisplay graph;
    graph.resize(1100, 600);
    Frame f;
    f.low = 100e6;
    f.high = 108e6;
    f.db.assign(8, -80.f);
    f.db[6] = -10.f;
    graph.showFrame(f);
    graph.show();
    app.processEvents();
    auto click = [&](int x, Qt::MouseButton button) {
        QPoint p(x, 150);
        QMouseEvent event(QEvent::MouseButtonPress, p, graph.mapToGlobal(p), button, button, Qt::NoModifier);
        QApplication::sendEvent(&graph, &event);
    };
    if (graph.markerHz() != 106e6)
        return 1;
    // In a sparse live trace the nearest plotted vertex wins.
    click(380, Qt::LeftButton);
    if (graph.markerHz() != 103e6)
        return 14;
    click(310, Qt::LeftButton);
    if (graph.markerHz() != 102e6)
        return 2;
    const auto single = graph.grab().toImage();
    auto hover = [&](int x) {
        QPoint p(x, 150);
        QMouseEvent move(QEvent::MouseMove, p, graph.mapToGlobal(p), Qt::NoButton, Qt::NoButton,
                         Qt::NoModifier);
        QApplication::sendEvent(&graph, &move);
        return graph.grab().toImage();
    };
    auto cursor = hover(760);
    if (cursor == single || hover(900) == cursor || graph.markerHz() != 102e6)
        return 11;
    QEvent leave(QEvent::Leave);
    QApplication::sendEvent(&graph, &leave);
    if (graph.grab().toImage() != single)
        return 12;
    click(760, Qt::RightButton);
    if (graph.markerHz() != 102e6 || graph.grab().toImage() == single)
        return 3;
    click(760, Qt::RightButton);
    if (graph.grab().toImage() != single)
        return 4;
    // The box stays at the pointer even if the corresponding bin jumps 70 dB.
    f.db[5] = -10;
    graph.showFrame(f);
    auto jumped = hover(760);
    if (jumped == cursor || jumped.copy(773, 164, 188, 18) != cursor.copy(773, 164, 188, 18))
        return 15;
    f.db[5] = -80;
    graph.showFrame(f);
    QApplication::sendEvent(&graph, &leave);
    f.db[4] = -5.f;
    graph.showFrame(f);
    if (graph.markerHz() != 102e6)
        return 5;
    graph.trackPeak();
    if (graph.markerHz() != 104e6)
        return 6;
    f.settings.sweep = true;
    f.db[2] = std::numeric_limits<float>::quiet_NaN();
    graph.showFrame(f);
    click(380, Qt::LeftButton);
    if (graph.markerHz() != 104.5e6)
        return 7;
    const auto partial = graph.grab().toImage();
    if (hover(380) != partial || hover(810) == partial)
        return 13;
    QApplication::sendEvent(&graph, &leave);
    f.settings.sweep = false;
    f.settings.rate = 2e6;
    f.db[2] = -80;
    graph.clearTrace();
    for (int i = 0; i < 1000; i++) {
        f.processed = i * 70000ll;
        f.db[0] = i < 500 ? -12.f : -70.f;
        graph.showFrame(f);
    }
    auto latest = graph.grab().toImage();
    QPoint pos(400, 520);
    QWheelEvent wheel(pos, graph.mapToGlobal(pos), {}, QPoint(0, 6000), Qt::NoButton, Qt::NoModifier,
                      Qt::NoScrollPhase, false);
    QApplication::sendEvent(&graph, &wheel);
    const auto past = graph.grab().toImage();
    if (past == latest)
        return 9;
    graph.setReference(-20);
    if (graph.grab().toImage() == past)
        return 16;
    graph.setReference(0);
    if (graph.grab().toImage() != past)
        return 17;
    QMouseEvent live(QEvent::MouseButtonPress, pos, graph.mapToGlobal(pos), Qt::LeftButton, Qt::LeftButton,
                     Qt::NoModifier);
    QApplication::sendEvent(&graph, &live);
    if (graph.grab().toImage() != latest)
        return 10;
    // A burst of three detents needs one retune at the original RF anchor.
    int requests = 0;
    double target = 0, span = 0;
    graph.zoom = [&](double hz, double width) {
        ++requests;
        target = hz;
        span = width;
        graph.beginZoom(hz, width);
    };
    auto roll = [&](int angle) {
        QPoint at(308, 150);
        QWheelEvent ev(at, graph.mapToGlobal(at), {}, QPoint(0, angle), Qt::NoButton, Qt::NoModifier,
                       Qt::NoScrollPhase, false);
        QApplication::sendEvent(&graph, &ev);
    };
    auto settle = [] {
        QEventLoop loop;
        QTimer::singleShot(110, &loop, &QEventLoop::quit);
        loop.exec();
    };
    roll(240);
    roll(60);
    roll(60);
    settle();
    const double ratio = 258. / 1034;
    if (requests != 1 || span != 1e6 || std::abs(target + (ratio - .5) * span - (100e6 + ratio * 8e6)) > .01)
        return 18;
    roll(120);
    f.low = target - span / 2;
    f.high = f.low + span;
    graph.showFrame(f);
    settle();
    if (requests != 2 || span != 500000)
        return 19;
    roll(120);
    graph.clearTrace();
    settle();
    if (requests != 2)
        return 20;
    f.db.assign(1024, -112.f);
    f.db[840] = -42;
    graph.showFrame(f);
    if (graph.suggestedReference() != -30)
        return 21;
    graph.clearTrace();
    return graph.markerHz() == 0 ? 0 : 8;
}
