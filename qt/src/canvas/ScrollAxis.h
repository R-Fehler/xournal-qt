/*
 * xournal-qt: a finger that scrolls keeps to one direction, as on a phone (qt/docs/features/scrolling.md, "One finger
 * keeps to one direction"): which one its first movement chose. Used by the canvas (CanvasInput) and by the page grid
 * and the library grid (TouchAxisLock).
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <cmath>

#include <QPointF>

namespace xqt {

enum class ScrollAxis {
    Undecided,   ///< the finger did not move far enough yet
    Free,        ///< it started clearly diagonal: both ways
    Vertical,    ///< up and down only, until it is lifted
    Horizontal,  ///< sideways only
};

/// The finger chooses once it moved this far (px): less than what makes a Flickable take a drag (10)
inline constexpr double SCROLL_AXIS_PX = 8.0;
/// Steeper than 60° is up and down, flatter than 30° sideways, between them free
inline const double SCROLL_AXIS_TAN = std::sqrt(3.0);

/// What a finger that moved by `d` from where it went down scrolls
inline ScrollAxis scrollAxisOf(QPointF d) {
    const double dx = std::abs(d.x()), dy = std::abs(d.y());
    if (std::hypot(dx, dy) < SCROLL_AXIS_PX) {
        return ScrollAxis::Undecided;
    }
    return dy >= dx * SCROLL_AXIS_TAN ? ScrollAxis::Vertical
         : dx >= dy * SCROLL_AXIS_TAN ? ScrollAxis::Horizontal
                                      : ScrollAxis::Free;
}

}  // namespace xqt
