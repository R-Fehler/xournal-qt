/*
 * xournal-qt: the speed of two fingers scrolling on a touchpad when they are lifted: what the content glides on with
 * (qt/docs/features/scrolling.md). Used by the canvas (CanvasInput) and by the lists and grids (FlickableGlide).
 *
 * Which phases a platform sends:
 *   - Wayland, macOS: begin, updates, end. The speed is that of the last WINDOW_MS, by the events' own times (a busy UI
 *     thread takes many events at once). The end comes up to 100 ms after the last movement: with one finger left on
 *     the touchpad libinput waits that long before it calls the scroll ended.
 *   - X11 (and an app on XWayland, as the AppImage is): none. A touchpad's events look like a wheel's, only finer; that
 *     no more of them come is the end (NO_PHASE_END_MS).
 *   - Windows: none, but the system sends the glide itself, as more wheel events.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <vector>

#include <QPointF>

class QWheelEvent;

namespace xqt {

class WheelGlide {
public:
    /// The speed is measured over this much of the scroll's end
    static constexpr double WINDOW_MS = 120.0;
    /// The fingers rested before they were lifted: no glide (longer than libinput's wait for the other finger)
    static constexpr double REST_MS = 110.0;
    /// Without phases: the fingers were lifted when nothing came for this long (a touchpad sends every 7 to 12 ms)
    static constexpr int NO_PHASE_END_MS = 40;

    /// Whether this platform tells a touchpad's scroll neither its phases nor its glide (X11)
    static bool platformWithoutPhases();
    /// The event's own time (`now` when it has none, as in tests), in ms; only differences mean something
    static double timeOf(const QWheelEvent& e, double now);

    /// The fingers were put down (or the scroll is another's now): from nothing
    void reset();
    /// They moved the content by `delta` (px) at `t`
    void add(double t, QPointF delta);
    /// An event without a phase on a platform without them: whether it belongs to a scroll of the touchpad. A wheel's
    /// notches, and the parts of a notch a high-resolution wheel sends, are whole multiples of 15 (an eighth of 120).
    bool addWithoutPhase(double t, QPointF delta, const QWheelEvent& e);
    /// The fingers were lifted at `t`: the speed the content goes on with (px/ms; null: it stays). Forgets the scroll.
    QPointF lift(double t);
    /// (without phases: when they were lifted is not known)
    QPointF lift() { return lift(samples.empty() ? 0 : samples.back().t); }

    /// Between the first movement and the lift
    bool moving() const { return !samples.empty(); }

private:
    struct Sample {
        double t;
        QPointF delta;
    };
    std::vector<Sample> samples;
    bool fine = false;  ///< (without phases) the scroll had a delta no wheel sends: a touchpad
};

}  // namespace xqt
