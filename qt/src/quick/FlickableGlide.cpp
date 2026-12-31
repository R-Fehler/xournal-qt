#include "FlickableGlide.h"

#include <algorithm>
#include <cmath>

#include <QMetaObject>
#include <QWheelEvent>

#include "Clock.h"
#include "InputLog.h"

namespace xqt {

namespace {
constexpr double MAX_FLICK = 24000;  ///< px/s: the fastest a list goes, also after a finger (Qt's own limit is low)
constexpr double MIN_GLIDE = 0.06;  ///< px/ms: slower than this it stays where it is

double number(const QQuickItem* item, const char* name) { return item->property(name).toDouble(); }

/// Along one axis: `delta` px, within the content and its margins
void scroll(QQuickItem* item, double delta, const char* contentPos, const char* origin, const char* contentSize,
            double size, const char* before, const char* after) {
    const double lo = number(item, origin) - number(item, before);
    const double hi = number(item, origin) + number(item, contentSize) + number(item, after) - size;
    if (delta != 0 && hi > lo) {
        item->setProperty(contentPos, std::clamp(number(item, contentPos) - delta, lo, hi));
    }
}
}  // namespace

FlickableGlide::FlickableGlide(QObject* parent):
        QObject(parent), withoutPhases(WheelGlide::platformWithoutPhases()) {
    noMore.setSingleShot(true);
    noMore.setInterval(WheelGlide::NO_PHASE_END_MS);
    connect(&noMore, &QTimer::timeout, this, [this] { glideOn(glide.lift()); });
}

void FlickableGlide::setFlickable(QQuickItem* item) {
    if (item == target) {
        return;
    }
    if (target) {
        target->removeEventFilter(this);
    }
    target = item;
    glide.reset();
    noMore.stop();
    if (target) {
        target->installEventFilter(this);
        if (number(target, "maximumFlickVelocity") < MAX_FLICK) {
            target->setProperty("maximumFlickVelocity", MAX_FLICK);
        }
    }
    Q_EMIT flickableChanged();
}

bool FlickableGlide::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() != QEvent::Wheel || watched != target) {
        return false;
    }
    inputlog::event(event);
    auto* e = static_cast<QWheelEvent*>(event);
    if (e->modifiers() != Qt::NoModifier || !target->property("interactive").toBool() || !wheel(*e)) {
        return false;
    }
    e->accept();
    return true;
}

bool FlickableGlide::wheel(const QWheelEvent& e) {
    const QPointF delta =
            !e.pixelDelta().isNull() ? QPointF(e.pixelDelta()) : QPointF(e.angleDelta()) / 4.0;
    const double t = WheelGlide::timeOf(e, Clock::steady().nowMs());
    switch (e.phase()) {
        case Qt::NoScrollPhase: {
            if (!withoutPhases) {
                return false;  // a mouse wheel (or Windows, which glides itself)
            }
            const bool known = noMore.isActive();
            if (!glide.addWithoutPhase(t, delta, e)) {
                return false;  // a wheel, as far as can be told
            }
            if (!known) {
                QMetaObject::invokeMethod(target, "cancelFlick");
            }
            moveBy(delta);
            noMore.start();
            return true;
        }
        case Qt::ScrollBegin:
            // Fingers on the touchpad: a glide stops (a quick swipe the same way adds to it)
            if (!begun || glide.moving()) {  // (Wayland: Qt sends the begin twice)
                const bool flicking = target->property("flicking").toBool();
                glide.reset(t, flicking ? QPointF(number(target, "horizontalVelocity"), number(target, "verticalVelocity")) / -1000.0 : QPointF());
                begun = true;
            }
            QMetaObject::invokeMethod(target, "cancelFlick");
            break;
        case Qt::ScrollUpdate:
            break;
        case Qt::ScrollMomentum:
            glide.reset();  // the platform glides itself (macOS): follow it, and nothing after its end
            moveBy(delta);
            return true;
        case Qt::ScrollEnd:
            begun = false;
            moveBy(delta);
            glide.add(t, delta);
            if (glide.moving()) {  // (Wayland sends the end twice)
                glideOn(glide.lift(t));
            }
            return true;
    }
    moveBy(delta);
    glide.add(t, delta);
    return true;
}

void FlickableGlide::moveBy(QPointF delta) {
    scroll(target, delta.x(), "contentX", "originX", "contentWidth", target->width(), "leftMargin", "rightMargin");
    scroll(target, delta.y(), "contentY", "originY", "contentHeight", target->height(), "topMargin", "bottomMargin");
}

void FlickableGlide::glideOn(QPointF v) {
    inputlog::lifted("a list", v);
    if (target && std::max(std::abs(v.x()), std::abs(v.y())) > MIN_GLIDE) {
        // (px/s; positive moves towards the beginning, as the deltas)
        QMetaObject::invokeMethod(target, "flick", Q_ARG(double, v.x() * 1000), Q_ARG(double, v.y() * 1000));
    }
}

}  // namespace xqt
