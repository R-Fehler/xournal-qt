#include "CanvasInput.h"

#include <utility>

#include "PenHover.h"

#include <algorithm>
#include <cmath>

#include <QGuiApplication>
#include <QNativeGestureEvent>
#include <QStyleHints>
#include <QPointingDevice>
#include <QTabletEvent>
#include <QTouchEvent>
#include <QWheelEvent>

#include "control/ToolEnums.h"
#include "control/settings/ButtonConfig.h"
#include "control/settings/SettingsEnums.h"
#include "control/ToolHandler.h"
#include "control/settings/Settings.h"
#include "control/tools/CursorSelectionType.h"
#include "control/tools/EditSelection.h"
#include "gui/inputdevices/InputUtils.h"
#include "model/Point.h"
#include "undo/UndoRedoHandler.h"
#include "util/Assert.h"
#include "util/Point.h"

#include "CanvasPage.h"
#include "CanvasView.h"
#include "StickyNotes.h"
#include "MarkdownBoxResize.h"
#include "MarkdownEditor.h"
#include "PenGestures.h"
#include "Snip.h"
#include "session/DocumentSession.h"
#include "session/PenPressure.h"

namespace xqt {

namespace {
/// How long touch still waits once the pen is away ("touch" / "timeout" setting; upstream's HandRecognition waits a
/// second, here nothing: with proximity, touch is ignored while the pen is near anyway)
constexpr int PALM_TIMEOUT_MS = 0;
/// Up to which height the pen counts as near ("touch" / "nearHeight", percent of what the pen can tell; 100: as far
/// as it is noticed at all)
constexpr int NEAR_HEIGHT_PERCENT = 100;
/// A tap is at most this long.
constexpr double TAP_MAX_MS = 250.0;
constexpr double DOUBLE_TAP_MS = 350.0;    ///< the second tap comes this soon after the first
constexpr double DOUBLE_TAP_PX = 60.0;     ///< ... and this close to it
constexpr double TAP_SLOP_PX = 16.0;  // Krita's TOUCH_SLOP
/// A pen held down counts as held still while it stays this close to where it went down (a hand shakes a little;
/// a pen is more precise than a finger, and a short slow stroke must stay a stroke)
constexpr double PEN_HOLD_SLOP_PX = 6.0;
/// A middle click (the page fits): pressed and let go within this time (and not moved beyond the drag distance)
constexpr guint32 MIDDLE_CLICK_MS = 500;
/// How long a finger or the pen is held still for what can be done here
constexpr int LONG_PRESS_MS = 500;

GdkModifierType toGdkModifiers(Qt::KeyboardModifiers m) {
    int s = 0;
    if (m & Qt::ShiftModifier) s |= GDK_SHIFT_MASK;
    if (m & Qt::ControlModifier) s |= GDK_CONTROL_MASK;
    if (m & Qt::AltModifier) s |= GDK_MOD1_MASK;
    if (m & Qt::MetaModifier) s |= GDK_SUPER_MASK;
    return static_cast<GdkModifierType>(s);
}
}  // namespace

CanvasInput::CanvasInput(CanvasView& view, QObject* parent): QObject(parent), view(view), clock(&view.getClock()) {
    // A finger held still: the same as a right click (the window then offers paste and the rest)
    longPressTimer.setSingleShot(true);
    longPressTimer.setInterval(LONG_PRESS_MS);
    connect(&longPressTimer, &ClockTimer::timeout, this, [this] {
        cancelFingerStroke();  // (held still while drawing with the finger: the dot it began is taken back)
        longPressFired = true;
        Q_EMIT this->view.contextRequested(this->view.getViewController().viewToScreen(touchSessionStartPos));
    });
    // The pen held still with the pen or highlighter: the same
    penHoldTimer.setSingleShot(true);
    penHoldTimer.setInterval(LONG_PRESS_MS);
    connect(&penHoldTimer, &ClockTimer::timeout, this, [this] { penHeld(); });
    // The pen resting at the end of a stroke: hold to straighten
    straightenTimer.setSingleShot(true);
    connect(&straightenTimer, &ClockTimer::timeout, this, [this] { penRested(); });
    wheelSnapTimer.setSingleShot(true);
    wheelSnapTimer.setInterval(180);
    connect(&wheelSnapTimer, &ClockTimer::timeout, this, [this] { this->view.getViewController().endScroll({}); });
    wheelEndTimer.setSingleShot(true);
    wheelEndTimer.setInterval(WheelGlide::NO_PHASE_END_MS);
    connect(&wheelEndTimer, &ClockTimer::timeout, this, [this] {
        const QPointF v = wheelGlide.lift();
        if (!deviceClassPressed && touches.empty()) {  // (not under a pen or a finger that came down meanwhile)
            endWheelScroll(v);
        }
    });
    markTapTimer.setSingleShot(true);
    markTapTimer.setInterval(static_cast<int>(DOUBLE_TAP_MS));
    connect(&markTapTimer, &ClockTimer::timeout, this, [this] { this->view.offerComment(lastTapPos); });
    setClock(*clock);
}

void CanvasInput::setClock(Clock& to) {
    clock = &to;
    for (ClockTimer* timer: {&longPressTimer, &penHoldTimer, &straightenTimer, &wheelSnapTimer, &wheelEndTimer,
                              &markTapTimer}) {
        timer->setClock(to);
    }
}

void CanvasInput::startPenHold(const Event& event) {
    penHoldFired = false;
    penHoldTimer.stop();
    // Only with the pen or highlighter (the press began a stroke) or the hand; not on a selection, which the pen
    // moves then, nor on the setsquare or the compass being dragged
    if (event.deviceClass != DeviceClass::Pen || !inputRunning || draggingGeometryTool || curtainPress ||
        view.getSelection() || view.mixed().active() || !penHoldTool()) {
        return;
    }
    penHoldPos = event.viewPos;
    penHoldTimer.start();
}

void CanvasInput::armStraighten(const Event& event) {
    stopStraighten();
    if (event.deviceClass != DeviceClass::Pen || !inputRunning || !sequenceStartPage || view.textMode() ||
        view.isReadingOnly()) {
        return;
    }
    ToolHandler* h = view.getSession().getToolHandler();
    const ToolType tool = h->getToolType();
    const DrawingType drawing = h->getDrawingType();
    Settings& settings = *view.getSession().getSettings();
    if ((tool != TOOL_PEN && tool != TOOL_HIGHLIGHTER) ||
        (drawing != DRAWING_TYPE_DEFAULT && drawing != DRAWING_TYPE_SHAPE_RECOGNIZER) ||
        !pengestures::holdToStraighten(settings)) {
        return;
    }
    straightenArmed = true;
    straightenHoldMs = pengestures::holdTime(settings);
    straightenPos = event.viewPos;
}

void CanvasInput::trackStraighten(const Event& event) {
    if (!straightenArmed ||
        std::hypot(event.viewPos.x() - straightenPos.x(), event.viewPos.y() - straightenPos.y()) <=
                pengestures::HOLD_SLOP_PX) {
        return;  // (resting: the time runs on)
    }
    straightenPos = event.viewPos;
    straightenMovedMs = nowMs();
    straightenMoved = true;
    if (!straightenTimer.isActive()) {
        straightenTimer.start(straightenHoldMs);  // (moving on restarts nothing: penRested looks at the time)
    }
}

void CanvasInput::stopStraighten() {
    straightenTimer.stop();
    straightenArmed = false;
    straightenMoved = false;
    straightened = false;
}

void CanvasInput::penRested() {
    if (!straightenArmed || !straightenMoved || !deviceClassPressed || runningDeviceClass != DeviceClass::Pen ||
        !inputRunning) {
        return;
    }
    const double still = nowMs() - straightenMovedMs;
    if (still < straightenHoldMs) {
        straightenTimer.start(std::max(1, static_cast<int>(std::ceil(straightenHoldMs - still))));
        return;  // it moved meanwhile: wait for the rest of the time from then
    }
    CanvasPage* page = sequenceStartPage;
    if (!page && lastEvent) {
        page = view.pageAt(lastEvent->viewPos);
    }
    if (page && page->straightenStroke()) {
        straightenArmed = false;
        straightened = true;  // (the pen does nothing more until it is lifted)
        Q_EMIT view.updateRequested();
    }
    // (no shape: it may rest again later, after moving on)
}

bool CanvasInput::penHoldTool() const {
    const ToolType tool = view.getSession().getToolHandler()->getToolType();
    return (tool == TOOL_PEN || tool == TOOL_HIGHLIGHTER || tool == TOOL_HAND) && !view.textMode();
}

void CanvasInput::penHeld() {
    if (!deviceClassPressed || runningDeviceClass != DeviceClass::Pen || !inputRunning || !penHoldTool()) {
        return;
    }
    // Take back the dot the pen began: it was a long press, not writing (no element, nothing to undo)
    if (sequenceStartPage && lastEvent) {
        sequenceStartPage->onSequenceCancelEvent(DeviceId(static_cast<const GdkDevice*>(lastEvent->device)));
    }
    sequenceStartPage = nullptr;
    inputRunning = false;
    penHoldFired = true;
    Q_EMIT view.contextRequested(view.getViewController().viewToScreen(penHoldPos));
}

// --- tablet --------------------------------------------------------------------------------------------------------

bool CanvasInput::tabletEvent(QTabletEvent* e, QPointF viewPos) {
    if (fingerDrawing) {
        // The pen comes: the finger was a hand resting on the screen
        cancelFingerStroke();
        touchSessionIgnored = !touches.empty();
    }
    lastPenEventMs = nowMs();
    PenHover::instance().record(*e);
    if (penNear()) {
        lastNearMs = lastPenEventMs;
    }

    Event ev;
    ev.deviceClass = e->pointerType() == QPointingDevice::PointerType::Eraser ? DeviceClass::Eraser : DeviceClass::Pen;
    ev.viewPos = viewPos;
    ev.pressure = e->pressure();
    ev.timestamp = static_cast<guint32>(e->timestamp());
    ev.device = e->pointingDevice();
    ev.state = toGdkModifiers(e->modifiers());

    // xournal-qt: some pens switch the tool (e.g. the side button selects the eraser tool) through a proximity
    // change, possibly while the tip is down. Finish the running action of the previous tool first.
    if (inputRunning && runningDeviceClass && *runningDeviceClass != ev.deviceClass && lastEvent) {
        penHoldTimer.stop();
        stopStraighten();
        actionEnd(*lastEvent);
        deviceClassPressed = false;
        runningDeviceClass.reset();
    }

    hover = viewPos;
    hoverEraser = ev.deviceClass == DeviceClass::Eraser;
    Q_EMIT hoverChanged();

    switch (e->type()) {
        case QEvent::TabletPress:
            if (e->button() == Qt::LeftButton) {
                cancelTouchGesture();  // the pen always wins over touch
                deviceClassPressed = true;
                runningDeviceClass = ev.deviceClass;
                actionStart(ev);
                startPenHold(ev);
                armStraighten(ev);
            } else if (e->button() == Qt::MiddleButton || e->button() == Qt::RightButton) {
                // Port of StylusInputHandler: a barrel button press changes the tool; during a stroke, the stroke
                // ends and a new one starts with the button's tool.
                (e->button() == Qt::MiddleButton ? modifier2 : modifier3) = true;
                penHoldTimer.stop();
                stopStraighten();
                if (inputRunning) {
                    actionEnd(ev);
                    actionStart(ev);
                } else {
                    changeTool(ev);
                }
            }
            break;
        case QEvent::TabletMove:
            if (penHoldFired) {
                break;  // held still: the window offers what can be done here; nothing more until the pen is lifted
            }
            if (straightened) {
                break;  // the stroke became a shape: nothing more until the pen is lifted (no new stroke on another page)
            }
            if (penHoldTimer.isActive() && std::hypot(viewPos.x() - penHoldPos.x(), viewPos.y() - penHoldPos.y()) >
                                                   PEN_HOLD_SLOP_PX) {
                penHoldTimer.stop();  // it moved: writing (also when it rests later)
            }
            if (deviceClassPressed) {
                actionMotion(ev);
                trackStraighten(ev);
            }
            break;
        case QEvent::TabletRelease:
            if (e->button() == Qt::LeftButton) {
                penHoldTimer.stop();
                // (straightened: the release goes where the stroke ended, its page ends the input sequence)
                const Event release = straightened && lastEvent ? *lastEvent : ev;
                stopStraighten();
                if (penHoldFired) {
                    // The stroke was taken back when the long press was noticed: only the tool goes back (a barrel
                    // button may have lent another one)
                    penHoldFired = false;
                    if (ToolHandler* h = view.getSession().getToolHandler(); h->pointActiveToolToToolbarTool()) {
                        h->fireToolChanged();
                    }
                } else if (deviceClassPressed) {
                    actionEnd(release);
                }
                deviceClassPressed = false;
                runningDeviceClass.reset();
            } else if (e->button() == Qt::MiddleButton || e->button() == Qt::RightButton) {
                (e->button() == Qt::MiddleButton ? modifier2 : modifier3) = false;
                penHoldTimer.stop();
                stopStraighten();
                if (inputRunning) {
                    actionEnd(ev);
                    actionStart(ev);
                } else {
                    changeTool(ev);
                }
            }
            break;
        default:
            break;
    }
    return true;
}

void CanvasInput::proximityEvent(bool entered) {
    proximityEverSeen = true;
    lastPenEventMs = nowMs();
    if (penNear()) {
        lastNearMs = lastPenEventMs;  // near until now (leaving) / from now on (coming)
    }
    penInProximity = entered;
    PenHover::instance().setProximity(entered);
    if (entered && penNear()) {
        lastNearMs = lastPenEventMs;
    }
    if (!entered) {
        // Upstream: leaving resets the barrel buttons. A stroke still running (lost release) ends here.
        modifier2 = modifier3 = false;
        penHoldTimer.stop();
        penHoldFired = false;
        stopStraighten();
        if (inputRunning && lastEvent) {
            actionEnd(*lastEvent);
        }
        deviceClassPressed = false;
        runningDeviceClass.reset();
        hover.reset();
        Q_EMIT hoverChanged();
    }
}

// --- mouse ---------------------------------------------------------------------------------------------------------

bool CanvasInput::mouseEvent(QMouseEvent* e, QPointF viewPos) {
    const auto type = e->device() ? e->device()->type() : QInputDevice::DeviceType::Mouse;
    if (type != QInputDevice::DeviceType::Mouse && type != QInputDevice::DeviceType::TouchPad) {
        return true;  // synthesized from touch or tablet: the original event is handled
    }
    Event ev;
    ev.deviceClass = DeviceClass::Mouse;
    ev.viewPos = viewPos;
    ev.pressure = Point::NO_PRESSURE;
    ev.timestamp = static_cast<guint32>(e->timestamp());
    ev.device = e->pointingDevice();
    ev.state = toGdkModifiers(e->modifiers());

    switch (e->type()) {
        case QEvent::MouseButtonPress:
            if (deviceClassPressed) {
                break;  // upstream MouseInputHandler: one button at a time
            }
            linkPress.reset();  // (of a press whose release was lost)
            middlePress.reset();
            readPress.reset();
            readTextDragging = false;
            readWordPress = false;
            // The right button shows what can be done here, unless it was given a tool of its own
            if (e->button() == Qt::RightButton &&
                view.getSession().getSettings()->getButtonConfig(BUTTON_MOUSE_RIGHT)->getAction() == TOOL_NONE) {
                // On the setsquare or the compass it drags the tool instead (with a mouse, what two fingers do)
                if (onGeometryTool(viewPos)) {
                    modifier3 = true;
                    deviceClassPressed = true;
                    runningDeviceClass = DeviceClass::Mouse;
                    draggingGeometryTool = true;
                    lastGeometryPos = onGeometryPage(viewPos);
                    return true;
                }
                view.contextOnlyMenu = readsWithMouse(viewPos);
                Q_EMIT view.contextRequested(view.getViewController().viewToScreen(viewPos));
                view.contextOnlyMenu = false;
                return true;
            }
            modifier2 = e->button() == Qt::MiddleButton;
            modifier3 = e->button() == Qt::RightButton;
            deviceClassPressed = true;
            runningDeviceClass = DeviceClass::Mouse;
            // The middle button: a click fits the page as two taps do, a drag is the button's tool (the hand). Only
            // the mouse's: a barrel button reported as the middle button of the mouse (the pen near) stays the pen's.
            if (e->button() == Qt::MiddleButton && !penNear()) {
                middlePress = ev;
                view.getViewController().stopMomentum();
                return true;
            }
            // A link under a tool that a click on it follows: wait whether it is a click or a drag. (The object select
            // tool selects what it clicks; with nothing there it follows the link on the release, as with a tap.)
            if (e->button() == Qt::LeftButton &&
                view.getSession().getToolHandler()->getToolType() != TOOL_SELECT_OBJECT &&
                !(onGeometryTool(viewPos) && view.getSession().getToolHandler()->isDrawingTool()) &&
                view.curtain().handleAt(viewPos, curtainReach(DeviceClass::Mouse)) == CurtainLayer::Handle::None) {
                if (const auto link = view.hoverLinkAt(viewPos); link && clickFollowsLink(link->editing, e->modifiers())) {
                    linkPress = ev;
                    view.getViewController().stopMomentum();
                    return true;
                }
            }
            // Reading: the left button selects text as in any reader (the author, 2026-12-17: "on desktop people are
            // used to left click plus drag to select text")
            if (e->button() == Qt::LeftButton && readsWithMouse(viewPos)) {
                const bool again = lastReadClick &&
                                   ev.timestamp - lastReadClick->timestamp <=
                                           static_cast<guint32>(QGuiApplication::styleHints()->mouseDoubleClickInterval()) &&
                                   std::hypot(viewPos.x() - lastReadClick->viewPos.x(),
                                              viewPos.y() - lastReadClick->viewPos.y()) <= 6;
                readClicks = again ? readClicks + 1 : 1;
                lastReadClick = ev;
                view.getViewController().stopMomentum();
                if (readClicks >= 2) {
                    // Two clicks: the word; three: its line (CanvasView::selectPdfTextAt)
                    view.clearPdfTextSelection();
                    view.selectPdfTextAt(viewPos, readClicks >= 3);
                    readClicks = std::min(readClicks, 3);
                    readWordPress = true;
                    return true;  // (deviceClassPressed stays set: the release ends it)
                }
                readPress = ev;
                return true;
            }
            actionStart(ev);
            break;
        case QEvent::MouseMove:
            if (linkPress && deviceClassPressed && runningDeviceClass == DeviceClass::Mouse && view.readsTextFile() &&
                readsWithMouse(linkPress->viewPos) &&
                std::hypot(viewPos.x() - linkPress->viewPos.x(), viewPos.y() - linkPress->viewPos.y()) >
                        QGuiApplication::styleHints()->startDragDistance()) {
                readPress = std::exchange(linkPress, std::nullopt);  // a link's text is selected as any other
            }
            if (readTextDragging && deviceClassPressed && runningDeviceClass == DeviceClass::Mouse) {
                view.selectPdfTextBetween(readPress->viewPos, viewPos);
                break;
            }
            if (readPress && deviceClassPressed && runningDeviceClass == DeviceClass::Mouse) {
                if (std::hypot(viewPos.x() - readPress->viewPos.x(), viewPos.y() - readPress->viewPos.y()) <=
                    QGuiApplication::styleHints()->startDragDistance()) {
                    break;  // (still a click)
                }
                lastReadClick.reset();  // (a drag is no click: the next one starts counting again)
                // On PDF text: select from there; beside it, or with the hand taken for it: scroll, from where it was
                // pressed
                if (view.getSession().getToolHandler()->getToolType() != TOOL_HAND &&
                    view.selectPdfTextAt(readPress->viewPos, false)) {
                    readTextDragging = true;
                    view.selectPdfTextBetween(readPress->viewPos, viewPos);
                    break;
                }
                actionStart(*std::exchange(readPress, std::nullopt));
            }
            if (std::optional<Event>& held = linkPress ? linkPress : middlePress;
                held && deviceClassPressed && runningDeviceClass == DeviceClass::Mouse) {
                if (std::hypot(viewPos.x() - held->viewPos.x(), viewPos.y() - held->viewPos.y()) <=
                    QGuiApplication::styleHints()->startDragDistance()) {
                    break;  // (still a click)
                }
                // A drag: the tool starts where the mouse was pressed, as it would have
                const Event press = *std::exchange(held, std::nullopt);
                actionStart(press);
            }
            if (deviceClassPressed && runningDeviceClass == DeviceClass::Mouse) {
                actionMotion(ev);
            }
            break;
        case QEvent::MouseButtonRelease:
            if ((readPress || readWordPress) && deviceClassPressed && runningDeviceClass == DeviceClass::Mouse) {
                deviceClassPressed = false;
                runningDeviceClass.reset();
                modifier2 = modifier3 = false;
                if (readTextDragging || readWordPress) {
                    readTextDragging = readWordPress = false;  // the text stays selected, its actions beside it
                    readPress.reset();
                    break;
                }
                // A click: as before (the hand pressed and let go; it ends a selection of PDF text elsewhere)
                const Event press = *std::exchange(readPress, std::nullopt);
                if (view.hasPdfTextSelection() && !view.pdfTextSelectionContains(press.viewPos)) {
                    view.clearPdfTextSelection();
                }
                deviceClassPressed = true;
                runningDeviceClass = DeviceClass::Mouse;
                actionStart(press);
                actionEnd(ev);
                deviceClassPressed = false;
                runningDeviceClass.reset();
                break;
            }
            if (linkPress && deviceClassPressed && runningDeviceClass == DeviceClass::Mouse) {
                // A click on the link: followed, as a tap would (nothing was drawn)
                const QPointF at = std::exchange(linkPress, std::nullopt)->viewPos;
                deviceClassPressed = false;
                runningDeviceClass.reset();
                modifier2 = modifier3 = false;
                view.followLinkAt(at);
                break;
            }
            if (middlePress && deviceClassPressed && runningDeviceClass == DeviceClass::Mouse) {
                const Event press = *std::exchange(middlePress, std::nullopt);
                if (ev.timestamp - press.timestamp <= MIDDLE_CLICK_MS) {
                    // A middle click: the page fits (or its column, or the width), as with two taps
                    deviceClassPressed = false;
                    runningDeviceClass.reset();
                    modifier2 = modifier3 = false;
                    view.doubleTapAt(press.viewPos);
                    break;
                }
                actionStart(press);  // held still for long: the button's tool pressed and let go, as before
            }
            if (deviceClassPressed && runningDeviceClass == DeviceClass::Mouse) {
                actionEnd(ev);
                deviceClassPressed = false;
                runningDeviceClass.reset();
                modifier2 = modifier3 = false;
            }
            break;
        default:
            break;
    }
    return true;
}

bool CanvasInput::readsWithMouse(QPointF viewPos) const {
    const DocumentSession& s = view.getSession();
    // (the pages of a text written beside them are only read, whatever the tool)
    if (!s.keepsSource() && (!view.isReadingOnly() || s.isReadOnly() || view.textMode())) {
        return false;  // (a read-only file: as before)
    }
    if (view.replay()) {
        return false;
    }
    const ToolType toolType = s.getToolHandler()->getToolType();
    if ((!view.readsTextFile() && (isSelectToolType(toolType) || xoj::tool::isPdfSelectionTool(toolType))) ||
        toolType == TOOL_LASER_POINTER_PEN || toolType == TOOL_LASER_POINTER_HIGHLIGHTER) {
        return false;  // (the select tools select as they do; the laser points)
    }
    return view.curtain().handleAt(viewPos, curtainReach(DeviceClass::Mouse)) == CurtainLayer::Handle::None;
}

bool CanvasInput::clickFollowsLink(bool editing, Qt::KeyboardModifiers modifiers) const {
    if (modifiers & Qt::ControlModifier) {
        return true;  // Ctrl + click: always (as in text editors and browsers' editable pages)
    }
    if (editing) {
        return false;  // the text being written: the click puts the cursor there
    }
    if (view.hasAnySelection() || view.hasPdfTextSelection()) {
        return false;  // the click ends the selection first (as a tap does)
    }
    DocumentSession& s = view.getSession();
    if (s.isReadOnly() || view.isReadingOnly()) {
        return true;  // (for reading: every tool is the hand, the select tools select by dragging)
    }
    ToolHandler* h = s.getToolHandler();
    switch (h->getToolType()) {
        case TOOL_HAND:
        case TOOL_SELECT_RECT:
        case TOOL_SELECT_REGION:
        case TOOL_SELECT_MULTILAYER_RECT:
        case TOOL_SELECT_MULTILAYER_REGION:
        case TOOL_SELECT_OBJECT:
        case TOOL_SELECT_PDF_TEXT_LINEAR:
        case TOOL_SELECT_PDF_TEXT_RECT:
        case TOOL_ERASER:
        case TOOL_LASER_POINTER_PEN:
        case TOOL_LASER_POINTER_HIGHLIGHTER:
        case TOOL_DRAW_RECT:
        case TOOL_DRAW_ELLIPSE:
        case TOOL_DRAW_ARROW:
        case TOOL_DRAW_DOUBLE_ARROW:
        case TOOL_DRAW_COORDINATE_SYSTEM:
            return true;
        case TOOL_PEN:
        case TOOL_HIGHLIGHTER:
            // (a spline is drawn with clicks: those stay its points)
            return h->getDrawingType() != DRAWING_TYPE_SPLINE;
        default:
            return false;  // the text tool writes, the others place what they make: Ctrl + click
    }
}

// --- port of PenInputHandler -----------------------------------------------------------------------------------------

bool CanvasInput::changeTool(const Event& event) {
    // Port of StylusInputHandler::changeTool / MouseInputHandler::changeTool
    DocumentSession& session = view.getSession();
    Settings* settings = session.getSettings();
    ToolHandler* toolHandler = session.getToolHandler();
    bool toolChanged = false;

    if (event.deviceClass == DeviceClass::Mouse) {
        if (modifier2) {
            toolChanged = InputUtils::applyButton(toolHandler, settings, Button::BUTTON_MOUSE_MIDDLE);
        } else if (modifier3) {
            toolChanged = InputUtils::applyButton(toolHandler, settings, Button::BUTTON_MOUSE_RIGHT);
        } else {
            toolChanged = toolHandler->pointActiveToolToToolbarTool();
        }
    } else if (event.deviceClass == DeviceClass::Pen && modifier2) {
        toolChanged = InputUtils::applyButton(toolHandler, settings, Button::BUTTON_STYLUS_ONE);
    } else if (event.deviceClass == DeviceClass::Pen && modifier3) {
        toolChanged = InputUtils::applyButton(toolHandler, settings, Button::BUTTON_STYLUS_TWO);
    } else if (event.deviceClass == DeviceClass::Eraser) {
        toolChanged = InputUtils::applyButton(toolHandler, settings, Button::BUTTON_ERASER);
    } else {
        toolChanged = toolHandler->pointActiveToolToToolbarTool();
    }

    if (toolChanged) {
        ToolType toolType = toolHandler->getToolType();
        if (toolType == TOOL_TEXT) {
            toolHandler->selectTool(toolType);
        }
        toolHandler->fireToolChanged();
    }
    return true;
}

void CanvasInput::updateLastEvent(const Event& event) {
    lastEvent = event;
    if (view.pageAt(event.viewPos)) {
        lastHitEvent = event;
    }
}

double CanvasInput::curtainReach(DeviceClass device) {
    return device == DeviceClass::Touch ? CurtainLayer::FINGER_REACH : CurtainLayer::REACH;
}

void CanvasInput::endCurtainTouch() {
    if (touchCurtain || curtainGesture) {
        view.curtain().endDrag();
        view.curtain().endGesture();
    }
    touchCurtain = false;
    touchCurtainId = -1;
    curtainGesture = false;
    curtainGestureFingers = {-1, -1};
}

QPointF CanvasInput::onGeometryPage(QPointF viewPos) const {
    CanvasPage* page = view.geometryTool().page();
    return page ? pageCoordinates(*page, viewPos) : QPointF();
}

bool CanvasInput::onGeometryTool(QPointF viewPos) const {
    // Measured on the tool's own page: the same spot of another page is not the tool
    return view.geometryTool().visible() && view.geometryTool().contains(onGeometryPage(viewPos));
}

QPointF CanvasInput::pageCoordinates(CanvasPage& page, QPointF viewPos) const {
    const double zoom = view.getViewController().zoom();
    const QPointF topLeft = page.viewRect().topLeft();
    return QPointF((viewPos.x() - topLeft.x()) / zoom, (viewPos.y() - topLeft.y()) / zoom);
}

PositionInputData CanvasInput::getInputDataRelativeToCurrentPage(CanvasPage* page, const Event& event) const {
    // Port of AbstractInputHandler::getInputDataRelativeToCurrentPage
    xoj_assert(page != nullptr);
    PositionInputData pos = {};
    const QPointF topLeft = page->viewRect().topLeft();
    pos.x = event.viewPos.x() - topLeft.x();
    pos.y = event.viewPos.y() - topLeft.y();
    pos.pressure = Point::NO_PRESSURE;
    if (penpressure::changesWidth(*view.getSession().getSettings(),
                                  view.getSession().getToolHandler()->getToolType())) {
        pos.pressure = event.pressure;
    }
    pos.state = event.state;
    pos.timestamp = event.timestamp;
    pos.deviceId = DeviceId(static_cast<const GdkDevice*>(event.device));
    // Drawing while the setsquare or the compass is out: the line follows its nearest edge. Only for the pen and
    // the highlighter - the eraser must reach everything, also what lies under the tool.
    const ToolType drawing = view.getSession().getToolHandler()->getToolType();
    if (view.geometryTool().visible() && page == view.geometryTool().page() &&
        (drawing == TOOL_PEN || drawing == TOOL_HIGHLIGHTER)) {
        const double zoom = view.getViewController().zoom();
        const QPointF snapped = view.geometryTool().snap(QPointF(pos.x / zoom, pos.y / zoom));
        pos.x = snapped.x() * zoom;
        pos.y = snapped.y() * zoom;
    }
    return pos;
}

double CanvasInput::inferPressureValue(const PositionInputData& pos, CanvasPage* page) {
    // Port of PenInputHandler::inferPressureValue
    PositionInputData lastPos = getInputDataRelativeToCurrentPage(page, *this->lastEvent);

    double dt = (pos.timestamp - lastPos.timestamp) / 10.0;
    double distance = xoj::util::Point<double>(pos.x, pos.y).distance(xoj::util::Point<double>(lastPos.x, lastPos.y));
    double inverseSpeed = dt / (distance + 0.001);

    // Arctan is used here for its sigmoid-like shape, so that lim inverseSpeed->infinity (newPressure) is finite.
    double newPressure = 3.142 / 2.0 + std::atan(inverseSpeed * 3.14 - 1.3);
    // This weighted average both smooths abrupt changes and causes an initial increase in pressure.
    newPressure = std::min(newPressure, 2.0) / 5.0 + this->lastPressure * 4.0 / 5.0;
    // Handle the single-point case.
    if (distance == 0) {
        newPressure = std::sqrt(dt / 10.0) - 0.1;
    }
    this->lastPressure = newPressure;
    return (newPressure * 1.1 + 0.8) / 2.0;
}

double CanvasInput::filterPressure(const PositionInputData& pos, CanvasPage* page) {
    // Port of PenInputHandler::filterPressure
    if (pressureMode == PressureMode::NO_PRESSURE) {
        return Point::NO_PRESSURE;
    }
    double filteredPressure;
    if (pressureMode == PressureMode::INFERRED_PRESSURE) {
        filteredPressure = inferPressureValue(pos, page);
    } else {
        // On some devices, the pressure value of some events is missing. Use the last recorded pressure value then.
        if (pos.pressure == Point::NO_PRESSURE) {
            filteredPressure = lastPressure;
        } else {
            filteredPressure = pos.pressure;
            lastPressure = pos.pressure;
        }
    }
    Settings* settings = view.getSession().getSettings();
    xoj_assert(settings->getMinimumPressure() >= 0.01);
    return std::max(settings->getMinimumPressure(), filteredPressure * settings->getPressureMultiplier());
}

void CanvasInput::handleScrollEvent(const Event& event) {
    // Port of PenInputHandler::handleScrollEvent: the hand tool drags the document with the pointer.
    if (lastEvent) {
        view.getViewController().panBy(event.viewPos - lastEvent->viewPos);
    }
}

bool CanvasInput::actionStart(const Event& event) {
    view.pressBegins(event.viewPos);  // (a new comment with nothing on it goes, unless the press is on it)
    markTapTimer.stop();
    CanvasPage* currentPage = view.pageAt(event.viewPos);
    this->updateLastEvent(event);

    if (!changeTool(event)) {
        return false;
    }
    this->lastPressure = 0.0;  // used for pressure inference

    ToolHandler* toolHandler = view.getSession().getToolHandler();
    const ToolType toolType = toolHandler->getToolType();
    this->inputRunning = toolType != TOOL_IMAGE;
    view.getViewController().stopMomentum();

    this->sequenceStartPage = currentPage;
    this->pressViewPos = event.viewPos;
    this->pressTimeMs = nowMs();
    this->toggleOnTap.reset();
    // The curtain over everything: a press on its handles works them; on the black nothing is written, erased or
    // followed (the hand still scrolls, and a tap shows the handles); while its handles are shown, a press on the
    // black moves it, a press beside it hides them (and goes on as usual).
    this->curtainPress.reset();
    this->curtainScrolls = false;
    if (CurtainLayer& curtain = view.curtain(); curtain.visible()) {
        const CurtainLayer::Handle handle = curtain.handleAt(event.viewPos, curtainReach(event.deviceClass));
        if (handle != CurtainLayer::Handle::None) {
            this->curtainPress = handle;
            this->sequenceStartPage = nullptr;
            if (curtain.handlesShown() || handle != CurtainLayer::Handle::Body) {
                curtain.beginDrag(handle, event.viewPos);  // (an edge pushed also with the handles hidden)
            } else {
                this->curtainScrolls = toolType == TOOL_HAND;
            }
            return true;
        }
        curtain.setHandlesShown(false);
    }
    // A text file edited: the pen and the mouse put the cursor into the text, whatever the tool (a drag selects)
    // (the snip tool snips there too: Snip.h)
    const bool snipping = snip::isArmed() && isSelectToolType(toolType);
    if (view.textMode() && toolType != TOOL_HAND && !snipping) {
        this->textPress = true;
        if ((event.state & GDK_CONTROL_MASK) && (view.followLinkAt(event.viewPos) || view.tapAt(event.viewPos))) {
            return true;  // Ctrl + click: a link is followed (as in text editors)
        }
        if (currentPage) {
            const QPointF p = pageCoordinates(*currentPage, event.viewPos);
            view.textPress(*currentPage, p.x(), p.y());
        }
        return true;
    }
    // A read-only document (a Markdown file shown): every tool is the hand. A document shown for reading only (the
    // reference beside another one): every tool but the select tools, which select to copy
    // (elements: not in a text file, CanvasView::readsTextFile).
    const bool textTool = xoj::tool::isPdfSelectionTool(toolType);
    const bool selectTool = isSelectToolType(toolType) || textTool;
    const bool readingTool = textTool || (selectTool && !view.readsTextFile());
    // The laser pointer changes nothing: it points on documents shown for reading too
    const bool laser = toolType == TOOL_LASER_POINTER_PEN || toolType == TOOL_LASER_POINTER_HIGHLIGHTER;
    this->readOnlyPress = (view.getSession().isReadOnly() || (view.isReadingOnly() && !readingTool)) &&
                          toolType != TOOL_HAND && !laser && !snipping;  // (a snip only reads)
    // (the window's read only: a stroke tried with a writing tool is told once, CanvasView::writingRefused)
    this->refusedPress = this->readOnlyPress && !selectTool && view.isReadingOnly() &&
                         !view.getSession().isReadOnly() && !view.replay();
    if (view.replay() && !snipping) {
        // replaying (qt/docs/features/timeline.md): every tool scrolls, a tap goes to its moment
        this->readOnlyPress = true;
    }
    if (toolType == TOOL_HAND || this->readOnlyPress) {
        return true;  // the hand tool does not change the selection (scrolling keeps it)
    }

    // The handle of a Markdown text box (written on the page, or selected alone): a drag sets its width
    if (view.boxResize().press(event.viewPos)) {
        return true;
    }

    // Select more (qt/touch-multiselect): a press on the selection moves it, and if it does not move it was a tap that
    // takes away what is there (actionEnd); a press beside it keeps it: a tap there adds what is there, a rectangle or
    // lasso what it encloses (CanvasPage)
    const bool selectMore = view.selectingMore();

    // Several sticky notes selected (with elements of the page): a press in the selection moves it all; elsewhere it
    // ends the selection. Ctrl or Shift with a select tool: what is there joins it or leaves it (CanvasPage).
    if (view.mixed().active()) {
        const bool add = (event.state & (GDK_SHIFT_MASK | GDK_CONTROL_MASK)) && isSelectToolType(toolType);
        if (!add) {
            CanvasPage* page = view.mixed().selectedPage();
            const PositionInputData pos = this->getInputDataRelativeToCurrentPage(page, event);
            const double zoom = view.getViewController().zoom();
            if (view.mixed().contains(*page, pos.x / zoom, pos.y / zoom)) {
                if (!view.isReadingOnly()) {
                    view.mixed().startDrag(pos.x / zoom, pos.y / zoom);
                    if (selectMore) {
                        toggleOnTap = event.viewPos;
                    }
                }
                return true;  // (for reading only: it stays, to be copied)
            }
        }
        if (!add && !selectMore) {
            view.clearSelection();
            changeTool(event);
            if (toolHandler->isDrawingTool()) {
                return true;  // a press beside the selection only ends it
            }
        }
    }

    // Port of PenInputHandler::actionStart (selection part): a press on the selection moves, resizes or rotates it
    // (or deletes it: the × button); a press elsewhere ends it.
    if (EditSelection* selection = view.getSelection()) {
        bool changeSelection = true;
        if ((event.state & GDK_SHIFT_MASK) && isSelectToolTypeSingleLayer(toolType)) {
            changeSelection = false;  // Shift with a select tool adds to the selection
        }
        if ((event.state & GDK_CONTROL_MASK) && isSelectToolType(toolType)) {
            changeSelection = false;  // xournal-qt: Ctrl too (and a sticky note there joins the selection)
        }
        if (changeSelection) {
            CanvasPage* selectionPage = static_cast<CanvasPage*>(selection->getView());
            PositionInputData selectionPos = this->getInputDataRelativeToCurrentPage(selectionPage, event);
            const CursorSelectionType selType =
                    selection->getSelectionTypeForPos(selectionPos.x, selectionPos.y, view.getZoom());
            if (selType && view.isReadingOnly()) {
                return true;  // for reading only: the selection stays as it is (to copy it), nothing moves
            }
            if (selType) {
                if (selType == CURSOR_SELECTION_MOVE && modifier3) {
                    selection->copySelection();
                }
                selection->mouseDown(selType, selectionPos.x, selectionPos.y);
                view.selectionDragStarts(selType);  // (a move may end in a sticky note, or leave one)
                if (selectMore && selType == CURSOR_SELECTION_MOVE) {
                    toggleOnTap = event.viewPos;
                }
                return true;
            }
            if (!selectMore) {
                view.clearSelection();
                changeTool(event);
                // Stop here: a tap outside the selection only deselects, it does not also draw.
                if (toolHandler->isDrawingTool()) {
                    return true;
                }
            }
        }
    }

    // Selected PDF text: a press somewhere else unselects it (a press on a knob never reaches the canvas).
    if (view.hasPdfTextSelection() && !view.pdfTextSelectionContains(event.viewPos)) {
        view.clearPdfTextSelection();
        if (toolHandler->isDrawingTool()) {
            return true;  // that press only unselects, as with a selection of elements
        }
    }

    // The setsquare or the compass: only a press with the right mouse button takes it along (like two fingers on
    // it). Pen and left button draw, and the line follows the nearest edge of the tool.
    if (modifier3 && onGeometryTool(event.viewPos)) {
        draggingGeometryTool = true;
        lastGeometryPos = onGeometryPage(event.viewPos);
        return true;
    }

    if (currentPage) {
        PositionInputData pos = this->getInputDataRelativeToCurrentPage(currentPage, event);
        if (penpressure::own(*view.getSession().getSettings(), toolHandler->getToolType()) == false) {
            pressureMode = PressureMode::NO_PRESSURE;  // a pen of constant width: nothing is guessed either
        } else if (pos.pressure != Point::NO_PRESSURE) {
            pressureMode = PressureMode::DEVICE_PRESSURE;
        } else if (view.getSession().getSettings()->isPressureGuessingEnabled()) {
            pressureMode = PressureMode::INFERRED_PRESSURE;
        } else {
            pressureMode = PressureMode::NO_PRESSURE;
        }
        pos.pressure = this->filterPressure(pos, currentPage);
        const bool handled = currentPage->onButtonPressEvent(pos);
        if (selectMore && view.notes().moving()) {
            toggleOnTap = event.viewPos;  // (the selected note: moved, or a tap takes it away)
        }
        return handled;
    }
    return true;
}

bool CanvasInput::actionMotion(const Event& event) {
    ToolHandler* toolHandler = view.getSession().getToolHandler();
    this->changeTool(event);

    if (curtainPress) {
        if (view.curtain().dragging()) {
            view.curtain().dragTo(event.viewPos);
        } else if (curtainScrolls && deviceClassPressed) {
            handleScrollEvent(event);
        }
        this->updateLastEvent(event);
        return true;
    }

    if (draggingGeometryTool) {
        // In the coordinates of the tool's page, wherever the pointer is (over another page, between the pages)
        if (view.geometryTool().page()) {
            const QPointF onPage = onGeometryPage(event.viewPos);
            view.geometryTool().moveBy(onPage - lastGeometryPos);
            lastGeometryPos = onPage;
        }
        this->updateLastEvent(event);
        return true;
    }

    if (this->textPress) {
        if (MarkdownEditor* editor = view.getMarkdownEditor(); editor && this->deviceClassPressed) {
            const QPointF p = pageCoordinates(editor->getPage(), event.viewPos);
            editor->mouseMoved(p.x(), p.y());  // select
        }
        this->updateLastEvent(event);
        return true;
    }
    if (toolHandler->getToolType() == TOOL_HAND || this->readOnlyPress) {
        if (this->deviceClassPressed) {
            this->handleScrollEvent(event);
        }
        this->updateLastEvent(event);
        return true;
    }

    // Select more: the selection pressed moves once the pointer went further than a tap does (a tap moves nothing)
    if (toggleOnTap) {
        if (barelyMoved(event)) {
            this->updateLastEvent(event);
            return true;
        }
        toggleOnTap.reset();
    }

    // The width of a Markdown text box being dragged (wherever the pointer is)
    if (view.boxResize().dragging()) {
        view.boxResize().dragTo(event.viewPos);
        this->updateLastEvent(event);
        return true;
    }

    // A sticky note being moved or resized (on its page, wherever the pointer is)
    if (view.notes().dragging()) {
        if (CanvasPage* notePage = view.notes().selectedPage()) {
            const PositionInputData pos = this->getInputDataRelativeToCurrentPage(notePage, event);
            const double zoom = view.getViewController().zoom();
            view.notes().dragTo(pos.x / zoom, pos.y / zoom);
        }
        this->updateLastEvent(event);
        return true;
    }

    // Several notes (with elements) being moved (on their page, wherever the pointer is)
    if (view.mixed().dragging()) {
        CanvasPage* page = view.mixed().selectedPage();
        const PositionInputData pos = this->getInputDataRelativeToCurrentPage(page, event);
        const double zoom = view.getViewController().zoom();
        view.mixed().dragTo(pos.x / zoom, pos.y / zoom);
        this->updateLastEvent(event);
        return true;
    }

    // Port of PenInputHandler::actionMotion (selection part)
    if (EditSelection* selection = view.getSelection()) {
        const bool isShiftDown = event.state & GDK_SHIFT_MASK;
        bool handleSelectionMove = true;
        if (isSelectToolTypeSingleLayer(toolHandler->getToolType()) && !selection->isMoving() &&
            (isShiftDown || this->deviceClassPressed)) {
            handleSelectionMove = false;  // drawing another rectangle/lasso (to add with Shift)
        }
        if (handleSelectionMove) {
            CanvasPage* selectionPage = static_cast<CanvasPage*>(selection->getView());
            PositionInputData pos = this->getInputDataRelativeToCurrentPage(selectionPage, event);
            if (selection->isMoving()) {
                selection->mouseMove(pos.x, pos.y, pos.isAltDown());
            }
            this->updateLastEvent(event);
            return true;
        }
    }

    // Check if page was left / entered
    CanvasPage* lastEventPage = lastEvent ? view.pageAt(lastEvent->viewPos) : nullptr;
    CanvasPage* lastHitEventPage = lastHitEvent ? view.pageAt(lastHitEvent->viewPos) : nullptr;
    CanvasPage* currentPage = view.pageAt(event.viewPos);

    if (!toolHandler->isSinglePageTool()) {
        /*
         * Upstream: when the input sequence moved from one page to another without stopping, fake an end point in the
         * old page and a start point in the new page (only once the new page was entered).
         */
        if (this->deviceClassPressed && currentPage && currentPage != sequenceStartPage && lastHitEventPage) {
            this->actionEnd(*this->lastHitEvent);
            this->updateLastEvent(event);
            bool result = this->actionStart(event);
            this->updateLastEvent(event);
            return result;
        }
        // The input sequence started outside of a page and moved into one: fake a start point in the page.
        if (this->deviceClassPressed && currentPage && !lastEventPage && !lastHitEventPage) {
            bool result = this->actionStart(event);
            this->updateLastEvent(event);
            return result;
        }
    }

    // Single-page tools always work on the page where they started.
    if (this->sequenceStartPage && toolHandler->isSinglePageTool()) {
        PositionInputData pos = getInputDataRelativeToCurrentPage(sequenceStartPage, event);
        if (!toolHandler->acceptsOutOfPageEvents()) {
            const QRectF r = sequenceStartPage->viewRect();
            pos.x = std::clamp(pos.x, 0.0, r.width());
            pos.y = std::clamp(pos.y, 0.0, r.height());
        }
        pos.pressure = this->filterPressure(pos, sequenceStartPage);
        bool result = sequenceStartPage->onMotionNotifyEvent(pos);
        this->updateLastEvent(event);
        return result;
    }

    if (currentPage) {
        PositionInputData pos = getInputDataRelativeToCurrentPage(currentPage, event);
        pos.pressure = this->filterPressure(pos, currentPage);
        bool result = currentPage->onMotionNotifyEvent(pos);
        this->updateLastEvent(event);
        return result;
    }

    this->updateLastEvent(event);
    return false;
}

bool CanvasInput::isClick(const Event& release) const {
    const double moved = std::hypot(release.viewPos.x() - pressViewPos.x(), release.viewPos.y() - pressViewPos.y());
    if (release.deviceClass == DeviceClass::Mouse) {
        // A click of the mouse: however long it took, as long as it did not move beyond the drag distance
        return moved <= QGuiApplication::styleHints()->startDragDistance();
    }
    return nowMs() - pressTimeMs <= TAP_MAX_MS * 1.5 && moved <= TAP_SLOP_PX / 2;
}

bool CanvasInput::barelyMoved(const Event& release) const {
    const double moved = std::hypot(release.viewPos.x() - pressViewPos.x(), release.viewPos.y() - pressViewPos.y());
    return moved <= (release.deviceClass == DeviceClass::Mouse ? QGuiApplication::styleHints()->startDragDistance()
                                                               : TAP_SLOP_PX / 2);
}

bool CanvasInput::actionEnd(const Event& event) {
    view.pressEnds();
    ToolHandler* toolHandler = view.getSession().getToolHandler();
    // Select more: the selection was pressed and not moved (a tap on it): what is there leaves it (or joins it)
    const std::optional<QPointF> tapped = std::exchange(toggleOnTap, std::nullopt);
    const std::optional<QPointF> toggle =
            tapped && barelyMoved(event) && view.movingSelection() ? tapped : std::nullopt;
    if (std::exchange(this->curtainPress, std::nullopt)) {
        // The curtain: a drag of it ends; a tap on the black shows its handles
        if (view.curtain().dragging()) {
            view.curtain().endDrag();
            if (isClick(event)) {
                view.curtain().setHandlesShown(true);  // (a tap close to an edge is a tap on the black)
            }
        } else if (isClick(event)) {
            view.curtain().setHandlesShown(true);
        } else if (curtainScrolls && view.getViewController().snapping()) {
            view.getViewController().endScroll({});
        }
        curtainScrolls = false;
        this->sequenceStartPage = nullptr;
        if (toolHandler->pointActiveToolToToolbarTool()) {
            toolHandler->fireToolChanged();
        }
        this->inputRunning = false;
        return false;
    }
    if (std::exchange(this->textPress, false)) {
        if (MarkdownEditor* editor = view.getMarkdownEditor()) {
            editor->mouseReleased();
        }
        this->sequenceStartPage = nullptr;
        this->inputRunning = false;
        return false;
    }
    if (std::exchange(this->readOnlyPress, false)) {
        // A read-only document: nothing was written; a tap may be a link, else at an edge it turns the page
        const bool click = isClick(event);
        if (click && !view.tapAt(event.viewPos)) {
            view.edgeTap(event.viewPos);
        } else if (view.getViewController().snapping()) {
            view.getViewController().endScroll({});  // (dragged: to rest on a page)
        }
        if (std::exchange(this->refusedPress, false) && !click) {
            Q_EMIT view.writingRefused(event.viewPos);  // (a stroke tried on a page for reading only)
        }
        this->sequenceStartPage = nullptr;
        this->inputRunning = false;
        return false;
    }
    // A marker tool tapped on a mark: a comment on it is offered (qt/docs/features/comments.md), no dot is left. (Marks
    // are strokes on the page: the stroke being drawn is none yet.)
    if (const ToolType tool = toolHandler->getToolType();
        this->sequenceStartPage && isClick(event) && !view.hasAnySelection() &&
        (tool == TOOL_HIGHLIGHTER || xoj::tool::isPdfSelectionTool(tool)) &&
        view.markAt(event.viewPos) != CanvasView::MarkHit::None) {
        this->sequenceStartPage->onSequenceCancelEvent(DeviceId(static_cast<const GdkDevice*>(event.device)));
        view.clearPdfTextSelection();
        view.offerComment(event.viewPos);
        draggingGeometryTool = false;
        this->sequenceStartPage = nullptr;
        if (toolHandler->pointActiveToolToToolbarTool()) {
            toolHandler->fireToolChanged();
        }
        this->inputRunning = false;
        return false;
    }
    if (view.boxResize().dragging()) {
        // The width of a Markdown text box: one undo step (nothing else: no tap, no release on a page)
        view.boxResize().endDrag();
        this->sequenceStartPage = nullptr;
        if (toolHandler->pointActiveToolToToolbarTool()) {
            toolHandler->fireToolChanged();
        }
        this->inputRunning = false;
        return false;
    }
    if (EditSelection* selection = view.getSelection(); selection && (!view.isReadingOnly() || selection->isMoving())) {
        view.endSelectionDrag();  // (mouseUp; a move into or out of a sticky note changes the layer too)
    }
    if (view.mixed().dragging()) {
        view.mixed().endDrag();  // (one undo step; let go over another page: there)
    }
    // A sticky note moved or resized: one undo step; the release goes to its page (where the press was)
    CanvasPage* notePage = view.notes().dragging() ? view.notes().selectedPage() : nullptr;
    if (notePage) {
        view.notes().endDrag();
    }

    if (notePage) {
        PositionInputData pos = getInputDataRelativeToCurrentPage(notePage, event);
        notePage->onButtonReleaseEvent(pos);
    } else if (this->sequenceStartPage && toolHandler->isSinglePageTool()) {
        PositionInputData pos = getInputDataRelativeToCurrentPage(this->sequenceStartPage, event);
        pos.pressure = this->filterPressure(pos, this->sequenceStartPage);
        this->sequenceStartPage->onButtonReleaseEvent(pos);
    } else {
        // Use the last active page if there is no page under the pointer (input left the page and stopped outside).
        CanvasPage* currentPage = view.pageAt(event.viewPos);
        if (!currentPage && this->lastHitEvent) {
            currentPage = view.pageAt(this->lastHitEvent->viewPos);
        }
        if (currentPage) {
            PositionInputData pos = getInputDataRelativeToCurrentPage(currentPage, event);
            pos.pressure = this->filterPressure(pos, currentPage);
            currentPage->onButtonReleaseEvent(pos);
        }
    }

    if (toggle) {
        view.toggleAt(*toggle);
    }

    // A tap with the hand or a select tool that selected nothing: maybe a PDF link.
    const ToolType tt = toolHandler->getToolType();
    const bool tapTool = tt == TOOL_HAND || tt == TOOL_SELECT_RECT || tt == TOOL_SELECT_REGION ||
                         tt == TOOL_SELECT_MULTILAYER_RECT || tt == TOOL_SELECT_MULTILAYER_REGION ||
                         tt == TOOL_SELECT_OBJECT || tt == TOOL_SELECT_PDF_TEXT_LINEAR ||
                         tt == TOOL_SELECT_PDF_TEXT_RECT ||
                         // (pages whose text is beside them: the laser points while it is moved, a click goes to the text)
                         (view.getSession().keepsSource() &&
                          (tt == TOOL_LASER_POINTER_PEN || tt == TOOL_LASER_POINTER_HIGHLIGHTER));
    if (tapTool && !toggle && !view.hasAnySelection() && isClick(event) && !view.tapAt(event.viewPos) &&
        !view.offerComment(event.viewPos)) {
        view.edgeTap(event.viewPos);  // (reading: the edges turn the pages)
    }

    if (tt == TOOL_HAND && view.getViewController().snapping()) {
        view.getViewController().endScroll({});  // the hand dragged the pages: to rest on one
    }

    draggingGeometryTool = false;
    this->sequenceStartPage = nullptr;
    if (toolHandler->pointActiveToolToToolbarTool()) {
        toolHandler->fireToolChanged();
    }
    this->inputRunning = false;
    return false;
}

// --- touch: navigation, gestures, palm rejection ------------------------------------------------------------------

// --- a finger on a selection of elements: the handles are for fingers too, not only for pen and mouse ---

bool CanvasInput::startTouchSelection(QPointF viewPos) {
    toggleOnTap.reset();
    if (!pressTouchSelection(viewPos)) {
        return false;
    }
    if (view.selectingMore() && view.movingSelection()) {
        toggleOnTap = viewPos;  // (select more: let go without moving it, it was a tap: endTouchSelection)
    }
    return true;
}

bool CanvasInput::pressTouchSelection(QPointF viewPos) {
    if (view.boxResize().press(viewPos, true)) {
        return true;  // the handle of a Markdown text box: the finger sets its width
    }
    EditSelection* selection = view.getSelection();
    if (!selection && !view.isReadingOnly() && view.mixed().active()) {
        // Several notes (with elements): a finger in the selection moves it all
        CanvasPage* page = view.mixed().selectedPage();
        Event ev;
        ev.viewPos = viewPos;
        ev.pressure = Point::NO_PRESSURE;
        const PositionInputData pos = getInputDataRelativeToCurrentPage(page, ev);
        const double zoom = view.getViewController().zoom();
        if (!view.mixed().contains(*page, pos.x / zoom, pos.y / zoom)) {
            return false;
        }
        view.mixed().startDrag(pos.x / zoom, pos.y / zoom);
        return true;
    }
    if (!selection && !view.isReadingOnly() && view.notes().hasSelection()) {
        // The selected sticky note: a finger on it moves it, on its handle resizes it
        CanvasPage* page = view.notes().selectedPage();
        Event ev;
        ev.viewPos = viewPos;
        ev.pressure = Point::NO_PRESSURE;
        const PositionInputData pos = getInputDataRelativeToCurrentPage(page, ev);
        const double zoom = view.getViewController().zoom();
        return view.notes().pressTouch(*page, pos.x / zoom, pos.y / zoom);
    }
    if (!selection || view.isReadingOnly()) {
        return false;  // (for reading only: a finger scrolls over a selection too, it never moves it)
    }
    auto* page = static_cast<CanvasPage*>(selection->getView());
    if (!page) {
        return false;
    }
    Event ev;
    ev.viewPos = viewPos;
    ev.pressure = Point::NO_PRESSURE;
    const PositionInputData pos = getInputDataRelativeToCurrentPage(page, ev);
    const CursorSelectionType type = selection->getSelectionTypeForPos(pos.x, pos.y, view.getZoom());
    if (!type) {
        return false;  // beside the selection: the finger scrolls as usual
    }
    selection->mouseDown(type, pos.x, pos.y);
    view.selectionDragStarts(type);
    return true;
}

void CanvasInput::moveTouchSelection(QPointF viewPos) {
    if (toggleOnTap) {
        // Select more: it moves once the finger went further than a tap does (a tap moves nothing)
        if (std::hypot(viewPos.x() - toggleOnTap->x(), viewPos.y() - toggleOnTap->y()) <= TAP_SLOP_PX) {
            return;
        }
        toggleOnTap.reset();
    }
    if (view.boxResize().dragging()) {
        view.boxResize().dragTo(viewPos);
        return;
    }
    if (view.notes().dragging()) {
        CanvasPage* page = view.notes().selectedPage();
        Event ev;
        ev.viewPos = viewPos;
        ev.pressure = Point::NO_PRESSURE;
        const PositionInputData pos = getInputDataRelativeToCurrentPage(page, ev);
        const double zoom = view.getViewController().zoom();
        view.notes().dragTo(pos.x / zoom, pos.y / zoom);
        return;
    }
    if (view.mixed().dragging()) {
        CanvasPage* page = view.mixed().selectedPage();
        Event ev;
        ev.viewPos = viewPos;
        ev.pressure = Point::NO_PRESSURE;
        const PositionInputData pos = getInputDataRelativeToCurrentPage(page, ev);
        const double zoom = view.getViewController().zoom();
        view.mixed().dragTo(pos.x / zoom, pos.y / zoom);
        return;
    }
    EditSelection* selection = view.getSelection();
    if (!selection) {
        touchSelection = false;
        return;
    }
    auto* page = static_cast<CanvasPage*>(selection->getView());
    if (!page || !selection->isMoving()) {
        return;
    }
    Event ev;
    ev.viewPos = viewPos;
    ev.pressure = Point::NO_PRESSURE;
    const PositionInputData pos = getInputDataRelativeToCurrentPage(page, ev);
    selection->mouseMove(pos.x, pos.y, false);
}

void CanvasInput::endTouchSelection() {
    // Select more: the finger on the selection did not move it (a tap): what is there leaves it, or joins it
    const std::optional<QPointF> tapped = std::exchange(toggleOnTap, std::nullopt);
    const std::optional<QPointF> toggle = tapped && view.movingSelection() ? tapped : std::nullopt;
    if (view.boxResize().dragging()) {
        view.boxResize().endDrag();
    }
    if (view.notes().dragging()) {
        view.notes().endDrag();
    }
    if (view.mixed().dragging()) {
        view.mixed().endDrag();
    }
    if (view.getSelection()) {
        view.endSelectionDrag();
    }
    touchSelection = false;
    touchSelectionId = -1;
    if (toggle) {
        view.toggleAt(*toggle);
    }
}

bool CanvasInput::penNear() const {
    if (deviceClassPressed && runningDeviceClass != DeviceClass::Mouse && runningDeviceClass != DeviceClass::Touch) {
        return true;  // writing
    }
    if (!penInProximity) {
        return false;
    }
    // A pen that tells its height is near only up to the height chosen in the settings
    int percent = NEAR_HEIGHT_PERCENT;
    view.getSession().getSettings()->getCustomElement("touch").getInt("nearHeight", percent);
    const PenHover& hover = PenHover::instance();
    return percent >= 100 || !hover.reportsHeight() || hover.height() * 100 <= percent;
}

bool CanvasInput::touchBlocked() const {
    // While the pen is near, touch is ignored (a hand resting on the screen while writing). Once it is away, touch
    // waits the time set in the settings (none by default); pens that never tell whether they are near count from
    // their last event instead.
    if (penNear()) {
        return true;
    }
    int waitMs = PALM_TIMEOUT_MS;
    view.getSession().getSettings()->getCustomElement("touch").getInt("timeout", waitMs);
    const double since = proximityEverSeen ? lastNearMs : lastPenEventMs;
    return nowMs() - since < waitMs;
}

bool CanvasInput::fingerDraws() const {
    DocumentSession& s = view.getSession();
    if (!s.getSettings()->getTouchDrawingEnabled() || deviceClassPressed) {
        return false;
    }
    // The hand scrolls; a document only to read (a Markdown file shown, the reference) and a text file edited
    // (the finger scrolls, a tap puts the cursor) are not drawn in
    return s.getToolHandler()->getToolType() != TOOL_HAND && !s.isReadOnly() && !view.isReadingOnly() &&
           !view.textMode();
}

void CanvasInput::cancelFingerStroke() {
    if (!fingerDrawing) {
        return;
    }
    fingerDrawing = false;
    fingerDrawingId = -1;
    if (inputRunning && sequenceStartPage && lastEvent) {
        sequenceStartPage->onSequenceCancelEvent(DeviceId(static_cast<const GdkDevice*>(lastEvent->device)));
    }
    sequenceStartPage = nullptr;
    inputRunning = false;
    deviceClassPressed = false;
    runningDeviceClass.reset();
    if (ToolHandler* h = view.getSession().getToolHandler(); h->pointActiveToolToToolbarTool()) {
        h->fireToolChanged();
    }
}

void CanvasInput::cancelTouchGesture() {
    cancelFingerStroke();
    endCurtainTouch();
    if (pinching) {
        view.getViewController().pinchEnd();
    }
    pinching = false;
    panning = false;
    touchSessionIgnored = !touches.empty();  // ignore the rest of the current touch session
    velocitySamples.clear();
    view.getViewController().stopMomentum();
}

void CanvasInput::undo() {
    DocumentSession& s = view.getSession();
    if (s.getUndoRedoHandler()->canUndo() && !view.isReadingOnly()) {
        s.clearSelectionEndText();
        s.getUndoRedoHandler()->undo();
    }
}

void CanvasInput::redo() {
    DocumentSession& s = view.getSession();
    if (s.getUndoRedoHandler()->canRedo() && !view.isReadingOnly()) {
        s.clearSelectionEndText();
        s.getUndoRedoHandler()->redo();
    }
}

QPointF CanvasInput::alongTouchAxis(QPointF pos, QPointF delta) {
    ViewController& vc = view.getViewController();
    if (touchSessionMaxPoints > 1) {
        touchAxis = ScrollAxis::Free;  // (what is left of a pinch)
    }
    QPointF back;
    if (touchAxis == ScrollAxis::Undecided) {
        touchAxis = scrollAxisOf(pos - touchSessionStartPos);
        if (touchAxis == ScrollAxis::Horizontal) {
            // On a page wider than the view, sideways is looking around on it: both ways
            const size_t page = view.documentLayout().nearestPage(vc.visibleContentRect().topLeft() + touchSessionStartPos,
                                                                  vc.zoom());
            if (page < view.pageCount() && view.pageViewRect(page).width() > vc.viewSize().width() + 0.5) {
                touchAxis = ScrollAxis::Free;
            }
        }
        // The first few pixels followed the finger both ways: those across the axis are taken back
        back = vc.scrollPosition() - touchStartScroll;
    }
    switch (touchAxis) {
        case ScrollAxis::Vertical: return {back.x(), delta.y()};
        case ScrollAxis::Horizontal: return {delta.x(), back.y()};
        default: return delta;
    }
}

bool CanvasInput::touchEvent(QTouchEvent* e, const MapToView& sceneToView) {
    ViewController& vc = view.getViewController();
    const double now = nowMs();

    if (e->type() == QEvent::TouchCancel) {
        cancelFingerStroke();
        if (view.boxResize().dragging()) {
            view.boxResize().endDrag();  // (the width as far as it was dragged)
        }
        if (pinching) {
            vc.pinchEnd();
        }
        if (toolGesture) {
            view.geometryTool().endGesture();
            toolGesture = false;
            toolGestureFingers = {-1, -1};
        }
        endCurtainTouch();
        touchOnCurtain = false;
        touches.clear();
        pinching = panning = false;
        touchSessionIgnored = false;
        return true;
    }

    if (touches.empty()) {
        // First finger: a new session. Palm rejection decides for the whole session.
        touchSessionIgnored = touchBlocked();
        if (!touchSessionIgnored) {
            vc.stopMomentum();
        }
        touchSessionMaxPoints = 0;
        touchSessionStartMs = now;
        markTapTimer.stop();  // (the finger goes on: the place it tapped may move away)
        if (!e->points().isEmpty()) {
            touchSessionStartPos = sceneToView(e->points().first().scenePosition());
            // On the curtain: with its handles shown the finger works them (or moves it), else it scrolls as usual
            // and a tap shows them. Nothing under the curtain is selected, moved or followed.
            endCurtainTouch();
            touchOnCurtain = false;
            if (!touchSessionIgnored) {
                CurtainLayer& curtain = view.curtain();
                const CurtainLayer::Handle handle = curtain.handleAt(touchSessionStartPos, CurtainLayer::FINGER_REACH);
                touchOnCurtain = handle != CurtainLayer::Handle::None;
                if (touchOnCurtain && (curtain.handlesShown() || handle != CurtainLayer::Handle::Body)) {
                    curtain.beginDrag(handle, touchSessionStartPos);
                    touchCurtain = true;
                    touchCurtainId = e->points().first().id();
                }
            }
            // On a selection of elements (inside it or on one of its handles) the finger works it, it does not scroll
            if (!touchSessionIgnored && !touchOnCurtain && startTouchSelection(touchSessionStartPos)) {
                touchSelection = true;
                touchSelectionId = e->points().first().id();
            }
        }
        touchSessionTravel = 0;
        touchAxis = ScrollAxis::Undecided;
        touchStartScroll = vc.scrollPosition();
        longPressFired = false;
        if (!touchSelection && !touchOnCurtain) {
            // (On a selection a finger drags it, held still as well: its actions are in the selection's pill. On the
            // curtain there is nothing to offer.)
            longPressTimer.start();
        }
        velocitySamples.clear();
    }

    std::vector<int> released;
    if (vc.rotated()) {
        // (the fingers that did not move this time: where they are in the view now, if the canvas turned)
        for (auto& [id, tp]: touches) {
            tp.pos = vc.screenToView(tp.screen);
        }
    }
    for (const auto& pt: e->points()) {
        const QPointF pos = sceneToView(pt.scenePosition());
        const QPointF screen = vc.viewToScreen(pos);
        if (pt.state() == QEventPoint::State::Pressed) {
            touches[pt.id()] = TouchPoint{pos, screen};
            continue;
        }
        if (pt.state() == QEventPoint::State::Released) {
            released.push_back(pt.id());
        }
        if (auto it = touches.find(pt.id()); it != touches.end()) {
            it->second.pos = pos;
            it->second.screen = screen;
        }
    }
    touchSessionMaxPoints = std::max(touchSessionMaxPoints, static_cast<int>(touches.size()));

    // Drawing with the finger: the first finger of a touch draws with the tool, like the pen
    if (touchSessionMaxPoints == 1 && touches.size() == 1 && !fingerDrawing && !touchSessionIgnored &&
        !touchSelection && !touchOnCurtain && !longPressFired && fingerDraws()) {
        for (const auto& pt: e->points()) {
            if (pt.state() == QEventPoint::State::Pressed) {
                fingerDrawing = true;
                fingerDrawingId = pt.id();
                deviceClassPressed = true;
                runningDeviceClass = DeviceClass::Touch;
                Event ev;
                ev.deviceClass = DeviceClass::Touch;
                ev.viewPos = touches[pt.id()].pos;
                ev.pressure = Point::NO_PRESSURE;
                ev.timestamp = static_cast<guint32>(e->timestamp());
                ev.device = e->pointingDevice();
                actionStart(ev);
                if (!penHoldTool()) {
                    longPressTimer.stop();  // (held still, only the pen and highlighter offer what can be done)
                }
                break;
            }
        }
    }
    if (fingerDrawing && touches.size() >= 2) {
        cancelFingerStroke();  // a second finger: the fingers scroll and zoom (upstream takes the stroke back too)
    }
    if (fingerDrawing) {
        for (const auto& pt: e->points()) {
            if (pt.id() != fingerDrawingId) {
                continue;
            }
            Event ev;
            ev.deviceClass = DeviceClass::Touch;
            ev.viewPos = sceneToView(pt.scenePosition());
            ev.pressure = Point::NO_PRESSURE;
            ev.timestamp = static_cast<guint32>(e->timestamp());
            ev.device = e->pointingDevice();
            touchSessionTravel = std::max(touchSessionTravel, std::hypot(ev.viewPos.x() - touchSessionStartPos.x(),
                                                                         ev.viewPos.y() - touchSessionStartPos.y()));
            if (touchSessionTravel > TAP_SLOP_PX) {
                longPressTimer.stop();  // it moved: a stroke, not a long press
            }
            if (pt.state() == QEventPoint::State::Released) {
                actionEnd(ev);
                deviceClassPressed = false;
                runningDeviceClass.reset();
                fingerDrawing = false;
                fingerDrawingId = -1;
            } else if (pt.state() == QEventPoint::State::Updated) {
                actionMotion(ev);
            }
        }
        for (int id: released) {
            touches.erase(id);
        }
        if (touches.empty()) {
            // The touch drew: no tap, double tap or fling
            longPressTimer.stop();
            touchSessionIgnored = false;
            velocitySamples.clear();
            fingerDrawingId = -1;
        }
        return true;
    }

    if (touchSessionMaxPoints > 1 || touchSessionTravel > TAP_SLOP_PX) {
        longPressTimer.stop();  // moved or a second finger: no long press
    }
    if (touchSessionMaxPoints >= 4 && !touchSessionIgnored) {
        // Four fingers or more: a gesture of the window (the pages, all documents), the canvas keeps still.
        if (pinching) {
            vc.pinchEnd();
            pinching = false;
        }
        panning = false;
        touchSessionIgnored = true;
        velocitySamples.clear();
    }

    if (touchSelection && !touchSessionIgnored) {
        // The finger that started on the selection leads it; more fingers neither zoom nor scroll now
        if (auto it = touches.find(touchSelectionId); it != touches.end()) {
            moveTouchSelection(it->second.pos);
        }
        panning = false;
    } else if (!touchSessionIgnored) {
        std::vector<QPointF> pts;
        std::vector<QPointF> screenPts;  // (the pinch is anchored on the screen: the canvas may turn under it)
        std::vector<int> ids;
        QPointF centroid, screenCentroid;
        for (const auto& [id, tp]: touches) {
            if (std::find(released.begin(), released.end(), id) == released.end()) {
                pts.push_back(tp.pos);
                screenPts.push_back(tp.screen);
                ids.push_back(id);
                centroid += tp.pos;
                screenCentroid += tp.screen;
            }
        }
        if (!pts.empty()) {
            centroid /= static_cast<double>(pts.size());
            screenCentroid /= static_cast<double>(pts.size());
        }
        // Two fingers on the setsquare or the compass: this touch belongs to the tool until the last finger is up.
        // It follows the first two fingers (a third one changes nothing).
        const QPointF pairCentre = pts.size() >= 2 ? (pts[0] + pts[1]) / 2 : centroid;
        // The curtain with its handles shown: a second finger turns the drag of the first into carrying, turning and
        // sizing it; two fingers on the black do the same
        if (touchCurtain && pts.size() >= 2) {
            view.curtain().endDrag();
            touchCurtain = false;
            curtainGesture = true;
            curtainGestureFingers = {-1, -1};
        }
        if (!curtainGesture && !touchCurtain && !toolGesture && !pinching && pts.size() >= 2 &&
            view.curtain().handlesShown() && view.curtain().covers(pairCentre)) {
            curtainGesture = true;
            curtainGestureFingers = {-1, -1};
        }
        if (!toolGesture && !curtainGesture && !touchCurtain && !pinching && pts.size() >= 2 &&
            onGeometryTool(pairCentre)) {
            toolGesture = true;
            toolGestureFingers = {-1, -1};
        }
        if (touchCurtain) {
            if (auto it = touches.find(touchCurtainId); it != touches.end()) {
                view.curtain().dragTo(it->second.pos);
                lastCentroid = it->second.pos;  // (where the finger is: a tap if it stays close)
            }
            panning = false;
        } else if (curtainGesture) {
            if (pts.size() >= 2 && view.curtain().visible()) {
                const double dist = std::hypot(pts[0].x() - pts[1].x(), pts[0].y() - pts[1].y());
                const double angle = std::atan2(pts[1].y() - pts[0].y(), pts[1].x() - pts[0].x());
                const std::pair<int, int> fingers{ids[0], ids[1]};
                if (fingers != curtainGestureFingers) {
                    view.curtain().beginGesture(pairCentre, angle, dist);
                    curtainGestureFingers = fingers;
                } else {
                    view.curtain().moveGesture(pairCentre, angle, dist);
                }
            } else {
                curtainGestureFingers = {-1, -1};  // one finger left: it rests
            }
            panning = false;
        } else if (toolGesture) {
            if (pts.size() >= 2 && view.geometryTool().visible()) {
                const double dist = std::hypot(pts[0].x() - pts[1].x(), pts[0].y() - pts[1].y());
                const double angle = std::atan2(pts[1].y() - pts[0].y(), pts[1].x() - pts[0].x());
                const std::pair<int, int> fingers{ids[0], ids[1]};
                if (fingers != toolGestureFingers) {
                    // Other fingers than before (one lifted, one set down): measured anew from here, nothing jumps
                    view.geometryTool().beginGesture(onGeometryPage(pairCentre), angle, dist);
                    toolGestureFingers = fingers;
                } else {
                    view.geometryTool().moveGesture(onGeometryPage(pairCentre), angle, dist);
                }
            } else {
                toolGestureFingers = {-1, -1};  // one finger left: it rests (neither the tool nor the page moves)
            }
            panning = false;
        } else if (pts.size() >= 2) {
            const double dist = std::hypot(pts[0].x() - pts[1].x(), pts[0].y() - pts[1].y());
            // The angle of the line between the first two fingers on the screen: twisted, they turn the canvas
            // (qt/docs/features/canvas-rotation.md)
            const double fingers = std::atan2(screenPts[1].y() - screenPts[0].y(), screenPts[1].x() - screenPts[0].x()) *
                                   180.0 / M_PI;
            if (!pinching) {
                pinchTwists = view.rotationGestureAllowed();
                vc.pinchBegin(screenCentroid, dist, pinchTwists ? std::optional(fingers) : std::nullopt);
                pinchStartDistance = dist;
                pinching = true;
            } else {
                touchSessionTravel += std::hypot(centroid.x() - lastCentroid.x(), centroid.y() - lastCentroid.y());
                // Upstream's "zoom gestures" setting: without it, two fingers only pan.
                const bool zoom = view.getSession().getSettings()->isZoomGesturesEnabled();
                vc.pinchUpdate(screenCentroid, zoom ? dist : pinchStartDistance,
                               pinchTwists ? std::optional(fingers) : std::nullopt);
                if (vc.twisting()) {
                    touchSessionTravel = std::max(touchSessionTravel, TAP_SLOP_PX + 1);  // (a twist is not a tap: no undo)
                }
            }
            lastCentroid = centroid;
            panning = false;
        } else if (pts.size() == 1) {
            if (pinching) {
                // 2 -> 1 fingers: continue as a pan from the remaining finger without a jump.
                vc.pinchEnd();
                pinching = false;
                panning = false;
                velocitySamples.clear();
            }
            if (!panning) {
                panning = true;
                lastCentroid = centroid;
            }
            const QPointF delta = centroid - lastCentroid;
            touchSessionTravel += std::hypot(delta.x(), delta.y());
            if (const QPointF scroll = alongTouchAxis(centroid, delta); !scroll.isNull()) {
                vc.panBy(scroll);
            }
            lastCentroid = centroid;
            velocitySamples.push_back({now, centroid});
            while (velocitySamples.size() > 2 && velocitySamples.front().t < now - 100.0) {
                velocitySamples.erase(velocitySamples.begin());
            }
        }
    }

    for (int id: released) {
        touches.erase(id);
    }
    if (touches.size() != 1) {
        panning = false;
    }
    if (touches.empty() && touchSelection) {
        endTouchSelection();
        longPressTimer.stop();
        longPressFired = false;
        touchSessionIgnored = false;
        velocitySamples.clear();
        return true;  // no tap, no double tap, no fling: that session belonged to the selection
    }
    if (touches.empty() && (touchCurtain || curtainGesture)) {
        // A tap close to an edge (it pushed nothing): a tap on the black, its handles
        const bool tap = touchCurtain && touchSessionMaxPoints == 1 && now - touchSessionStartMs <= TAP_MAX_MS &&
                         std::hypot(lastCentroid.x() - touchSessionStartPos.x(),
                                    lastCentroid.y() - touchSessionStartPos.y()) <= TAP_SLOP_PX;
        endCurtainTouch();
        if (tap) {
            view.curtain().setHandlesShown(true);
        }
        touchOnCurtain = false;
        longPressTimer.stop();
        longPressFired = false;
        touchSessionIgnored = false;
        velocitySamples.clear();
        return true;  // no tap, no undo, no fling: that touch worked the curtain
    }
    if (touches.empty() && toolGesture) {
        view.geometryTool().endGesture();
        toolGesture = false;
        toolGestureFingers = {-1, -1};
        longPressTimer.stop();
        longPressFired = false;
        touchSessionIgnored = false;
        velocitySamples.clear();
        return true;  // no tap, no two-finger undo, no double tap, no fling: that touch handled the tool
    }
    if (touches.empty()) {
        longPressTimer.stop();
        if (longPressFired) {
            longPressFired = false;
            touchSessionIgnored = false;
            velocitySamples.clear();
            return true;  // the window took over
        }
        if (!touchSessionIgnored) {
            if (pinching) {
                vc.pinchEnd();
                pinching = false;
            }
            const double duration = now - touchSessionStartMs;
            if (duration <= TAP_MAX_MS && touchSessionTravel <= TAP_SLOP_PX && touchSessionMaxPoints >= 2) {
                if (touchSessionMaxPoints == 2) {
                    undo();
                } else if (touchSessionMaxPoints == 3) {
                    redo();
                }
            } else if (duration <= TAP_MAX_MS && touchSessionTravel <= TAP_SLOP_PX && touchSessionMaxPoints == 1) {
                if (!touchOnCurtain) {
                    view.curtain().setHandlesShown(false);  // a tap beside the curtain hides its handles
                }
                if (touchOnCurtain) {
                    view.curtain().setHandlesShown(true);  // a tap on the black: its handles (never a link under it)
                    lastTapMs = 0;
                } else if (view.hasPdfTextSelection() && !view.pdfTextSelectionContains(touchSessionStartPos)) {
                    view.clearPdfTextSelection();  // a tap beside the selected text unselects it and nothing else
                    lastTapMs = 0;
                } else if (view.selectingMore() && view.toggleAt(touchSessionStartPos)) {
                    lastTapMs = 0;  // select more (the finger scrolls): what was tapped joined the selection or left it
                } else if (view.tapAt(touchSessionStartPos)) {
                    lastTapMs = 0;  // it was a PDF link: never the first tap of a double tap
                } else if (view.edgeTap(touchSessionStartPos)) {
                    lastTapMs = 0;  // reading: an edge turned the page (taps in a row turn more, no double tap)
                } else if (now - lastTapMs <= DOUBLE_TAP_MS &&
                           std::hypot(touchSessionStartPos.x() - lastTapPos.x(),
                                      touchSessionStartPos.y() - lastTapPos.y()) <= DOUBLE_TAP_PX) {
                    markTapTimer.stop();
                    view.doubleTapAt(touchSessionStartPos);
                    view.middleTap(touchSessionStartPos, 2);
                    lastTapMs = 0;
                } else {
                    lastTapMs = now;
                    lastTapPos = touchSessionStartPos;
                    markTapTimer.start();
                    view.middleTap(touchSessionStartPos, 1);  // (reading: the window may open its pill)
                }
            } else {
                QPointF v;
                if (velocitySamples.size() >= 2) {
                    const auto& a = velocitySamples.front();
                    const auto& b = velocitySamples.back();
                    const double dt = b.t - a.t;
                    if (dt > 5.0 && now - b.t < 50.0) {
                        v = (b.pos - a.pos) / dt;
                    }
                }
                if (touchAxis == ScrollAxis::Vertical) {
                    v.setX(0);
                } else if (touchAxis == ScrollAxis::Horizontal) {
                    v.setY(0);
                }
                // Momentum, or when snapping to pages (sideways, presenting) on to the page it comes to rest on
                if (!v.isNull() || vc.snapping()) {
                    vc.endScroll(v);
                }
            }
        }
        touchSessionIgnored = false;
        velocitySamples.clear();
    }
    return true;
}

// --- wheel / touchpad ----------------------------------------------------------------------------------------------

bool CanvasInput::wheelEvent(QWheelEvent* e, QPointF viewPos) {
    ViewController& vc = view.getViewController();
    if (e->modifiers() & Qt::ControlModifier) {
        vc.stopMomentum();
        wheelGlide.reset();
        wheelEndTimer.stop();
        vc.zoomBy(std::pow(1.0015, e->angleDelta().y()), viewPos);
        return true;
    }
    // (scrolling sideways, what cannot scroll up or down scrolls left or right; the canvas turned: the pages move
    // the way the fingers or the wheel go on the screen)
    const QPointF delta = vc.scrollDelta(vc.screenDeltaToView(
            !e->pixelDelta().isNull() ? QPointF(e->pixelDelta()) : QPointF(e->angleDelta()) / 120.0 * 48.0));
    const double now = nowMs();

    switch (e->phase()) {
        case Qt::NoScrollPhase:
            if (vc.snapping() && vc.groupFitsView()) {
                // Snapping to pages: a notch of the wheel (120) is a page
                const QPointF notches = vc.scrollDelta(vc.screenDeltaToView(
                        !e->angleDelta().isNull() ? QPointF(e->angleDelta()) : QPointF(e->pixelDelta()) * 2.5));
                wheelPages += notches.x();
                while (std::abs(wheelPages) >= 120.0) {
                    const int step = wheelPages > 0 ? -1 : 1;  // (up / left: back)
                    wheelPages += step * 120.0;
                    vc.stepPages(step);
                }
                break;
            }
            // Mouse wheel (no gesture phases): plain scrolling. On X11 the touchpad's comes like this too: it glides
            // on once nothing more comes.
            vc.stopMomentum();
            vc.panBy(delta);
            if (vc.snapping()) {
                wheelSnapTimer.start();  // (within a zoomed-in page: to rest once the wheel stops)
            } else if (wheelWithoutPhases && wheelGlide.addWithoutPhase(WheelGlide::timeOf(*e, now), delta, *e)) {
                wheelEndTimer.start();
            }
            break;
        case Qt::ScrollBegin:
            // Fingers on the touchpad: stop a running fling (a quick swipe the same way adds to it).
            if (!wheelScrolling || wheelGlide.moving()) {  // (Wayland: Qt sends the begin twice)
                wheelGlide.reset(WheelGlide::timeOf(*e, now), vc.momentum());
            }
            vc.stopMomentum();
            wheelScrolling = true;
            if (!delta.isNull()) {
                vc.panBy(delta);
                wheelGlide.add(WheelGlide::timeOf(*e, now), delta);
            }
            break;
        case Qt::ScrollUpdate:
            wheelScrolling = true;
            vc.panBy(delta);
            wheelGlide.add(WheelGlide::timeOf(*e, now), delta);
            break;
        case Qt::ScrollMomentum:
            // The platform generates the momentum itself (macOS): just follow it (when snapping, the view is on its
            // way to a page already), and add none after its end.
            wheelGlide.reset();
            if (!vc.snapping()) {
                vc.panBy(delta);
            }
            break;
        case Qt::ScrollEnd: {
            // Fingers lifted: continue with the recent velocity (like GTK's kinetic scrolling on touchpads).
            if (!std::exchange(wheelScrolling, false)) {
                break;  // (Wayland: Qt sends the end twice; the view is on its way already)
            }
            const double t = WheelGlide::timeOf(*e, now);
            if (!delta.isNull()) {
                vc.panBy(delta);
                wheelGlide.add(t, delta);
            }
            endWheelScroll(wheelGlide.lift(t));
            break;
        }
    }
    return true;
}

void CanvasInput::endWheelScroll(QPointF v) {
    ViewController& vc = view.getViewController();
    Q_EMIT touchpadLifted(v);
    if (!v.isNull() || vc.snapping()) {
        vc.endScroll(v);  // momentum, or on to the page it comes to rest on
    }
}

bool CanvasInput::nativeGestureEvent(QNativeGestureEvent* e, QPointF viewPos) {
    ViewController& vc = view.getViewController();
    if (e->gestureType() == Qt::ZoomNativeGesture) {
        vc.zoomBy(1.0 + e->value(), viewPos);
    } else if (e->gestureType() == Qt::RotateNativeGesture) {
        // The touchpad's turn (degrees, clockwise): the canvas turns about the pointer once it adds up to the start
        // of a turn, snapping to quarters (qt/docs/features/canvas-rotation.md)
        if (view.rotationGestureAllowed()) {
            vc.twistBy(e->value(), vc.viewToScreen(viewPos));
        }
    } else if (e->gestureType() == Qt::BeginNativeGesture) {
        vc.twistEnd();  // (a new gesture: its turn adds up from nothing)
    } else if (e->gestureType() == Qt::EndNativeGesture) {
        vc.twistEnd();
        vc.zoomGestureEnded();  // (the fingers left the touchpad)
    }
    return true;
}

}  // namespace xqt
