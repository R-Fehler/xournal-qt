/*
 * xournal-qt: XQT_LOG_INPUT=1 writes what the pen, touch, mouse and touchpad send to stderr
 * (qt/docs/development/windows.md, "Pen input"; the touchpad: qt/docs/features/scrolling.md).
 *
 * Per press: the event, its device (name, type, pointer type, capabilities), position, pressure, tilt, buttons, and
 * what the canvas makes of it; then the first few moves of each stroke, the release, and the pen's proximity; every wheel event with
 * its phase and deltas, and the glide the fingers left behind. Off by default; then each call costs one test of a static flag.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QPointF>

class QEvent;

namespace xqt::inputlog {

/// Whether XQT_LOG_INPUT is set (read once).
bool enabled();

/// An input event the window (or, for proximity, the application) got; logged once however many canvases see it.
void event(const QEvent* e);

/// What a canvas did with it: taken (it draws or scrolls) or passed on (to the controls, or unclaimed). `as` says how
/// the canvas treats it, e.g. "pen, pressure used" or "mouse (synthesized from the pen: ignored)".
void decision(const QEvent* e, bool taken, const char* as);

/// The fingers were lifted from the touchpad: `what` ("the canvas", "a list") glides on with this speed (px/ms)
void lifted(const char* what, QPointF velocity);

}  // namespace xqt::inputlog
