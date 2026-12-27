#include "TouchAxisLock.h"

#include <QGuiApplication>
#include <QQuickWindow>
#include <QTouchEvent>

namespace xqt {

namespace {
/// The item is in (or is) a list inside `grid` that scrolls sideways itself, as the hits on a card of the library
bool inSidewaysStrip(const QQuickItem* item, const QQuickItem* grid) {
    for (; item && item != grid; item = item->parentItem()) {
        if (item->inherits("QQuickFlickable") && item->property("interactive").toBool() &&
            item->property("contentWidth").toDouble() > item->width()) {
            return true;
        }
    }
    return false;
}
}  // namespace

// (through the application, before the canvas and the items: TouchGestures.cpp)
TouchAxisLock::TouchAxisLock(QObject* parent): QObject(parent) { qApp->installEventFilter(this); }

TouchAxisLock::~TouchAxisLock() {
    qApp->removeEventFilter(this);
    release();
}

void TouchAxisLock::setFlickable(QQuickItem* item) {
    if (item != target) {
        release();
        watching = false;
        target = item;
        Q_EMIT flickableChanged();
    }
}

void TouchAxisLock::release() {
    if (held && target) {
        target->setProperty("interactive", true);
    }
    held = false;
}

bool TouchAxisLock::eventFilter(QObject* watched, QEvent* event) {
    const QEvent::Type type = event->type();
    if ((type != QEvent::TouchBegin && type != QEvent::TouchUpdate && type != QEvent::TouchEnd &&
         type != QEvent::TouchCancel) ||
        !target || watched != target->window()) {
        return false;
    }
    if (type == QEvent::TouchCancel || type == QEvent::TouchEnd) {
        watching = false;
        release();
        return false;
    }
    const auto& points = static_cast<QTouchEvent*>(event)->points();
    if (type == QEvent::TouchBegin) {
        release();
        watching = points.size() == 1 && target->isVisible() && target->property("interactive").toBool() &&
                   target->contains(target->mapFromScene(points.first().scenePosition()));
        if (watching) {
            finger = points.first().id();
            start = points.first().scenePosition();
        }
        return false;
    }
    if (points.size() != 1 || points.first().id() != finger) {
        watching = false;  // a second finger: a pinch, the grid's as before
        release();
        return false;
    }
    if (watching) {
        const ScrollAxis axis = scrollAxisOf(points.first().scenePosition() - start);
        watching = axis == ScrollAxis::Undecided;
        if (axis == ScrollAxis::Horizontal) {
            // The finger is a swipe now, not a tap on what it went down on (it could come off on it again). A page
            // or a card held to be dragged keeps it (MouseArea.preventStealing), and so does a strip that scrolls
            // sideways itself.
            auto* item = qobject_cast<QQuickItem*>(static_cast<QTouchEvent*>(event)->exclusiveGrabber(points.first()));
            if (item && !item->keepMouseGrab() && !item->keepTouchGrab() && !inSidewaysStrip(item, target)) {
                item->ungrabMouse();
                item->ungrabTouchPoints();
            }
            held = true;
            target->setProperty("interactive", false);
        }
    }
    return false;  // never take the event away
}

}  // namespace xqt
