/*
 * xournal-qt: input handling of a canvas (one per tab).
 *
 * Pen and mouse: port of upstream's PenInputHandler / StylusInputHandler / MouseInputHandler (gui/inputdevices):
 * tool switching through ButtonConfig (eraser end / side button, barrel buttons, mouse buttons), pressure filtering
 * (minimum pressure, multiplier, pressure inference), page crossing for multi-page tools and forwarding to the
 * page (CanvasPage, which runs upstream's StrokeHandler / EraseHandler).
 *
 * Touchpad: two-finger scrolling with momentum after the fingers are lifted (WheelGlide.h: neither Wayland nor X11
 * reports kinetic scrolling, GTK/upstream Xournal++ add it themselves), pinch zoom; Ctrl + wheel zooms.
 *
 * Mouse: a middle click fits the page (as two taps do), a middle drag is the button's tool (the hand).
 *
 * Touch: navigation (pan with momentum, along one axis unless it starts diagonal, anchored pinch zoom), 2-finger
 * tap = undo, 3-finger tap = redo, and
 * Krita-style palm rejection: touch is ignored while the pen is in proximity, pressed or was used recently, and a
 * pen press cancels a running touch gesture. Drawing with the finger (upstream's "touchDrawing" setting, the tool
 * bar's toggle): one finger draws with the current tool like the pen (the hand tool still scrolls); a second
 * finger takes that stroke back, as upstream's TouchDrawingInputHandler does, and the fingers scroll and zoom.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <functional>
#include <map>
#include <optional>
#include <vector>

#include <QObject>
#include <QPointF>

#include "gui/inputdevices/PositionInputData.h"

#include "Clock.h"
#include "CurtainLayer.h"
#include "ScrollAxis.h"
#include "WheelGlide.h"

class QMouseEvent;
class QNativeGestureEvent;
class QTabletEvent;
class QTouchEvent;
class QWheelEvent;

namespace xqt {

class CanvasPage;
class CanvasView;

class CanvasInput: public QObject {
    Q_OBJECT
public:
    /// On the view's clock (CanvasView::getClock)
    explicit CanvasInput(CanvasView& view, QObject* parent = nullptr);
    /// The clock of its timing: taps, long presses, flicks, palm rejection, a pen held still (Clock.h)
    void setClock(Clock& clock);

    using MapToView = std::function<QPointF(QPointF scenePos)>;
    // All positions are in view (canvas item) coordinates. Return true if the event was consumed.
    bool tabletEvent(QTabletEvent* e, QPointF viewPos);
    bool touchEvent(QTouchEvent* e, const MapToView& sceneToView);
    bool mouseEvent(QMouseEvent* e, QPointF viewPos);
    bool wheelEvent(QWheelEvent* e, QPointF viewPos);
    bool nativeGestureEvent(QNativeGestureEvent* e, QPointF viewPos);
    void proximityEvent(bool entered);

    /// The platform tells no phases of a touchpad's scroll (X11): it ends when nothing more comes (WheelGlide.h; the
    /// platform's own answer until a test sets it)
    void setWheelWithoutPhases(bool without) { wheelWithoutPhases = without; }

    std::optional<QPointF> hoverPosition() const { return hover; }
    bool hoverIsEraser() const { return hoverEraser; }
    /// A click of the mouse on a link follows it (qt/docs/features/links.md, "Links with the mouse"): with the hand,
    /// the select tools and the tools that draw (a drag still draws), whatever the tool with Ctrl; on text being
    /// written (`editing`) only with Ctrl, a plain click puts the cursor there. Not while a selection is out (the click
    /// ends it) nor with a spline being drawn.
    bool clickFollowsLink(bool editing, Qt::KeyboardModifiers modifiers) const;

Q_SIGNALS:
    void hoverChanged();
    /// The fingers left the touchpad after a scroll; the view goes on with this speed (px/ms, null: it stays)
    void touchpadLifted(QPointF velocity);

private:
    enum class DeviceClass { Pen, Eraser, Mouse, Touch };
    struct Event {
        DeviceClass deviceClass = DeviceClass::Pen;
        QPointF viewPos;
        double pressure = -1.0;  // Point::NO_PRESSURE
        guint32 timestamp = 0;
        const void* device = nullptr;
        GdkModifierType state = GdkModifierType(0);
    };
    enum class PressureMode { NO_PRESSURE, DEVICE_PRESSURE, INFERRED_PRESSURE };

    // --- port of PenInputHandler ---
    bool actionStart(const Event& event);
    bool actionMotion(const Event& event);
    bool actionEnd(const Event& event);
    /// The release of a press that did not move (a tap, a click): it may follow a link
    bool isClick(const Event& release) const;
    bool changeTool(const Event& event);
    void updateLastEvent(const Event& event);
    PositionInputData getInputDataRelativeToCurrentPage(CanvasPage* page, const Event& event) const;
    /// A place on the canvas in the coordinates of a page (points).
    QPointF pageCoordinates(CanvasPage& page, QPointF viewPos) const;
    double filterPressure(const PositionInputData& pos, CanvasPage* page);
    double inferPressureValue(const PositionInputData& pos, CanvasPage* page);
    void handleScrollEvent(const Event& event);

    // --- touch ---
    bool touchBlocked() const;
    /// A finger that goes down now draws (the setting is on, a tool that draws, a document to write in)
    bool fingerDraws() const;
    /// The stroke of the drawing finger is taken back (a second finger, the pen, a long press)
    void cancelFingerStroke();
    /// This touch: the finger `fingerDrawingId` draws
    bool fingerDrawing = false;
    int fingerDrawingId = -1;
    void cancelTouchGesture();
    void undo();
    void redo();

    CanvasView& view;
    Clock* clock;  ///< (after `view`: it comes from the view)
    double nowMs() const { return clock->nowMs(); }

    // pen / mouse state (upstream PenInputHandler members)
    bool deviceClassPressed = false;
    bool readOnlyPress = false;  ///< a press on a read-only document: it only scrolls (and a tap follows a link)
    bool refusedPress = false;   ///< ... a press of a writing tool on a view for reading only (CanvasView::writingRefused)
    bool textPress = false;      ///< a press on a text file edited (CanvasView::textMode): cursor, drag selects
    bool modifier2 = false;  ///< first barrel button (upstream: button 2)
    bool modifier3 = false;  ///< second barrel button (upstream: button 3)
    bool inputRunning = false;
    std::optional<Event> lastEvent;
    std::optional<Event> lastHitEvent;
    CanvasPage* sequenceStartPage = nullptr;
    PressureMode pressureMode = PressureMode::NO_PRESSURE;
    double lastPressure = 0.0;
    std::optional<DeviceClass> runningDeviceClass;
    bool mousePanning = false;
    /// A mouse press on a link that a click follows: nothing starts until the mouse moves beyond the drag distance
    /// (then the press starts the tool where it was, and it draws as always) or is released (then the link is
    /// followed, and no dot is drawn).
    std::optional<Event> linkPress;
    /// A press of the mouse's middle button, the same way: a click (released soon, not moved beyond the drag
    /// distance) fits the page as two taps do (CanvasView::doubleTapAt); a drag starts the button's tool (the hand).
    std::optional<Event> middlePress;
    /// Reading (the window's read only) with the mouse's left button (qt/docs/features/zen.md, "Selecting text with
    /// the mouse"): a press waits as linkPress does. A drag that starts on PDF text selects from there to the mouse
    /// (readTextDragging); one that starts beside text scrolls as the hand; a click is a click. Two clicks select the
    /// word, three its line.
    std::optional<Event> readPress;
    bool readTextDragging = false;
    bool readWordPress = false;  ///< (the press of a double or triple click: its release only ends it)
    int readClicks = 0;
    std::optional<Event> lastReadClick;
    /// Is a mouse press here one for reading (the window's read only, a tool that does not select)?
    bool readsWithMouse(QPointF viewPos) const;

    // pen proximity / hover / palm rejection
    bool penInProximity = false;
    bool proximityEverSeen = false;
    double lastPenEventMs = -1e9;
    /// The last moment the pen was near (touching, or in proximity and not higher than the setting)
    double lastNearMs = -1e9;
    bool penNear() const;
    std::optional<QPointF> hover;
    bool hoverEraser = false;

    // touch gesture state (one session from the first finger down to the last finger up)
    struct TouchPoint {
        QPointF pos;     ///< view coordinates (mapped anew at every event: the canvas may have turned meanwhile)
        QPointF screen;  ///< screen (canvas item) coordinates
    };
    std::map<int, TouchPoint> touches;
    bool touchSessionIgnored = false;
    int touchSessionMaxPoints = 0;
    double touchSessionStartMs = 0;
    // Two taps in the same spot zoom in (or back out). A tap that opened a PDF link is not the first of them.
    double lastTapMs = 0;
    QPointF lastTapPos;
    /// A finger's tap on a mark offers a comment on it, once it is no double tap (qt/docs/features/comments.md)
    ClockTimer markTapTimer;
    /// Holding one finger still shows what can be done here (like a right click)
    ClockTimer longPressTimer;
    bool longPressFired = false;
    /// The same for the pen with the pen, highlighter or hand in hand: pressed and held still (it may shake a little)
    /// for the time of a long press. The dot it began is taken back, and the pen does nothing more until it is
    /// lifted. A pen that moved further first is writing: resting afterwards is not a long press.
    ClockTimer penHoldTimer;
    bool penHoldFired = false;
    QPointF penHoldPos;
    bool penHoldTool() const;
    void startPenHold(const Event& event);
    void penHeld();
    /// Hold to straighten (PenGestures.h): a stroke of the pen that rests a while before it is lifted becomes the
    /// shape recognised in it. Armed when the pen begins a freehand stroke with the setting on; the time counts
    /// from the last time the pen moved further than a hand shakes (`straightenPos`, when).
    ClockTimer straightenTimer;
    bool straightenArmed = false;
    bool straightenMoved = false;  ///< the pen moved away from where it went down (resting at the press: long press)
    bool straightened = false;     ///< done: the pen's moves are ignored until it is lifted
    QPointF straightenPos;
    double straightenMovedMs = 0;
    int straightenHoldMs = 0;
    void armStraighten(const Event& event);
    void trackStraighten(const Event& event);
    void stopStraighten();
    void penRested();
    /// The setsquare / compass is being dragged over the page
    bool draggingGeometryTool = false;
    QPointF lastGeometryPos;
    /// A finger on a selection of elements moves, resizes or rotates it (instead of scrolling the page).
    bool startTouchSelection(QPointF viewPos);
    /// (the finger on the selection: what it does)
    bool pressTouchSelection(QPointF viewPos);
    void moveTouchSelection(QPointF viewPos);
    void endTouchSelection();
    bool touchSelection = false;
    int touchSelectionId = -1;
    /// Two fingers on the setsquare / compass turn and size it instead of zooming the page
    /// A touch that went down with two fingers on the setsquare / compass: it belongs to the tool until the last
    /// finger is up (no scrolling, zooming, tapping or undo meanwhile)
    bool toolGesture = false;
    /// The two fingers the tool follows; other ones (a finger lifted, another one down) start measuring anew
    std::pair<int, int> toolGestureFingers{-1, -1};
    /// The curtain (CurtainLayer): a press of the pen or the mouse on it, and what it took (a handle, or the black
    /// itself); `curtainScrolls`: the hand on the black with the handles hidden scrolls as usual
    std::optional<CurtainLayer::Handle> curtainPress;
    bool curtainScrolls = false;
    /// How far a press may be from a handle of the curtain for this device
    static double curtainReach(DeviceClass device);
    /// A touch that began on the curtain: no long press, no link, a tap shows its handles
    bool touchOnCurtain = false;
    /// ... with its handles shown: the first finger drags what it is on (`touchCurtainId`), two fingers carry, turn
    /// and size it (`curtainGesture`, following `curtainGestureFingers`)
    bool touchCurtain = false;
    int touchCurtainId = -1;
    bool curtainGesture = false;
    std::pair<int, int> curtainGestureFingers{-1, -1};
    void endCurtainTouch();
    /// The setsquare / compass under this place of the view (in the coordinates of its page)?
    bool onGeometryTool(QPointF viewPos) const;
    QPointF onGeometryPage(QPointF viewPos) const;
    double touchSessionTravel = 0;
    QPointF touchSessionStartPos;
    QPointF pressViewPos;
    double pressTimeMs = 0;
    /// Select more is on and the press (or the finger) started moving the selection here (view coordinates): let go
    /// without moving it, it was a tap, and what is there leaves the selection or joins it (CanvasView::toggleAt)
    std::optional<QPointF> toggleOnTap;
    /// The release is where the press was (however long it took): a tap on the selection when select more is on
    bool barelyMoved(const Event& release) const;
    bool pinching = false;
    bool pinchTwists = false;  ///< the pinch may turn the canvas (CanvasView::rotationGestureAllowed, at its start)
    double pinchStartDistance = 1;
    bool panning = false;
    /// One finger scrolls along one axis from its first movement on, until it is lifted (ScrollAxis.h). After a pinch
    /// the finger left scrolls freely.
    ScrollAxis touchAxis = ScrollAxis::Undecided;
    QPointF touchStartScroll;  ///< where the view was when the finger came down
    /// How far one finger that moved on by `delta` to `pos` scrolls the view
    QPointF alongTouchAxis(QPointF pos, QPointF delta);
    QPointF lastCentroid;
    struct VelocitySample {
        double t;
        QPointF pos;
    };
    std::vector<VelocitySample> velocitySamples;

    /// Touchpad scrolling: the momentum when the fingers are lifted
    WheelGlide wheelGlide;
    bool wheelWithoutPhases = WheelGlide::platformWithoutPhases();
    bool wheelScrolling = false;  ///< between the begin and the end of a scroll with phases
    ClockTimer wheelEndTimer;     ///< (without phases) nothing came for a while: the fingers are up
    /// On with this speed, or on to the page it comes to rest on
    void endWheelScroll(QPointF velocity);
    /// Snapping to pages: wheel notches not yet turned into a page (120 each), and the pause after wheel scrolling
    /// within a zoomed-in page before it comes to rest
    double wheelPages = 0;
    ClockTimer wheelSnapTimer;
};

}  // namespace xqt
