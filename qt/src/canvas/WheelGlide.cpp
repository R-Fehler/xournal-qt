#include "WheelGlide.h"

#include <QGuiApplication>
#include <QWheelEvent>

namespace xqt {

bool WheelGlide::platformWithoutPhases() { return QGuiApplication::platformName() == QLatin1String("xcb"); }

double WheelGlide::timeOf(const QWheelEvent& e, double now) {
    return e.timestamp() != 0 ? static_cast<double>(e.timestamp()) : now;
}

void WheelGlide::reset() {
    samples.clear();
    fine = false;
}

void WheelGlide::add(double t, QPointF delta) {
    if (delta.isNull()) {
        return;  // (Qt sends a diagonal move twice, the second time without a delta)
    }
    samples.push_back({t, delta});
    while (samples.size() > 2 && samples.front().t < t - WINDOW_MS) {
        samples.erase(samples.begin());
    }
}

bool WheelGlide::addWithoutPhase(double t, QPointF delta, const QWheelEvent& e) {
    if (!samples.empty() && t - samples.back().t > REST_MS) {
        reset();  // another scroll
    }
    add(t, delta);
    fine = fine || e.angleDelta().x() % 15 != 0 || e.angleDelta().y() % 15 != 0;
    return fine;
}

QPointF WheelGlide::lift(double t) {
    QPointF v;
    if (samples.size() >= 2 && t - samples.back().t < REST_MS) {
        const double dt = samples.back().t - samples.front().t;
        QPointF distance;
        for (size_t i = 1; i < samples.size(); ++i) {
            distance += samples[i].delta;  // the first delta happened before the first time
        }
        if (dt > 5.0) {
            v = distance / dt;
        }
    }
    reset();
    return v;
}

}  // namespace xqt
