/*
 * xournal-qt: a list or grid glides on when the fingers leave the touchpad, as the canvas does
 * (qt/docs/features/scrolling.md). Qt Quick's Flickable stops dead: it leaves the glide to the platform, and only macOS
 * and Windows have one. In QML: `TouchpadMomentum { flickable: grid }`.
 *
 * It takes the touchpad's wheel events before the Flickable does (an event filter on it: Qt names the core pointer, not
 * the touchpad, as their device on Wayland, so a WheelHandler for touchpads does not always see them); a mouse
 * wheel's go on to the Flickable.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QObject>
#include <QPointer>
#include <QQuickItem>
#include <QTimer>

#include "WheelGlide.h"

class QWheelEvent;

namespace xqt {

class FlickableGlide: public QObject {
    Q_OBJECT
    /// The Flickable (GridView, ListView)
    Q_PROPERTY(QQuickItem* flickable READ flickable WRITE setFlickable NOTIFY flickableChanged)
    /// The platform sends no phases (X11): the scroll ends when nothing more comes. Set by tests.
    Q_PROPERTY(bool withoutPhases MEMBER withoutPhases)
public:
    explicit FlickableGlide(QObject* parent = nullptr);

    QQuickItem* flickable() const { return target.data(); }
    void setFlickable(QQuickItem* item);

    bool eventFilter(QObject* watched, QEvent* event) override;

Q_SIGNALS:
    void flickableChanged();

private:
    /// Whether the event was the touchpad's (the Flickable does not get it then)
    bool wheel(const QWheelEvent& e);
    void moveBy(QPointF delta);
    /// The fingers left the touchpad: on with this speed (px/ms)
    void glideOn(QPointF velocity);

    QPointer<QQuickItem> target;
    WheelGlide glide;
    QTimer noMore;  ///< (without phases) nothing came for a while: the fingers are up
    bool withoutPhases;
    bool begun = false;  ///< the fingers are on the touchpad
};

}  // namespace xqt
