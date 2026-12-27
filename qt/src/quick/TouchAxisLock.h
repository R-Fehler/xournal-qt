/*
 * xournal-qt: a grid that scrolls up and down stays where it is under a finger that started sideways
 * (qt/docs/features/scrolling.md). A Flickable begins to scroll as soon as a finger strayed far enough up or down,
 * however far it went sideways first. In QML: `TouchAxisLock { flickable: grid }`.
 *
 * The window's touch events are only looked at, never taken away (as in TouchGestures): the grid is not interactive
 * from the moment the finger chose sideways until it is lifted or a second finger comes (a pinch). What the finger went
 * down on lets it go then, as when the grid scrolls: a swipe is not a tap.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QObject>
#include <QPointF>
#include <QPointer>
#include <QQuickItem>

#include "ScrollAxis.h"

namespace xqt {

class TouchAxisLock: public QObject {
    Q_OBJECT
    /// The Flickable (GridView, ListView), one that scrolls up and down
    Q_PROPERTY(QQuickItem* flickable READ flickable WRITE setFlickable NOTIFY flickableChanged)
public:
    explicit TouchAxisLock(QObject* parent = nullptr);
    ~TouchAxisLock() override;

    QQuickItem* flickable() const { return target.data(); }
    void setFlickable(QQuickItem* item);

    bool eventFilter(QObject* watched, QEvent* event) override;

Q_SIGNALS:
    void flickableChanged();

private:
    /// The grid scrolls again (if this held it)
    void release();

    QPointer<QQuickItem> target;
    bool watching = false;  ///< one finger is down on the grid and has not chosen yet
    bool held = false;      ///< the grid is not interactive because of this
    int finger = -1;
    QPointF start;  ///< (scene)
};

}  // namespace xqt
