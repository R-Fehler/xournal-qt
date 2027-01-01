/*
 * xournal-qt: Qt Quick item showing a CanvasView (one document) and feeding it with input.
 *
 * Input: an event filter on the QQuickWindow takes tablet, touch, mouse, wheel and native gesture events inside the
 * item before Qt Quick's delivery agent (see ADR-0001). Accepted tablet events are not synthesized into mouse
 * events; events outside the item are left alone, so the pen keeps working on the QML controls.
 * Rendering: each visible page is a transform node with texture tiles (256 px) composed from the page buffer and
 * the overlay views (live strokes). Only dirty tiles are re-composed and re-uploaded; zooming scales the existing
 * tiles on the GPU until the page has been re-rendered at the new zoom. The setsquare or compass is a node of its own
 * over its page: pictures of it (GeometryToolPicture) under a transform, which is all that changes while it is moved,
 * turned or sized; they are drawn anew only for a new size or zoom, once that has been stable for a moment. They are
 * this item's (one set per canvas that shows the tool), at most 4096 pixels a side. The curtain (CurtainLayer) is a
 * node over everything, black rectangles under a transform, with its handles; it is drawn nowhere else.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <array>
#include <atomic>
#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include <QCursor>
#include <QMatrix4x4>
#include <QPointF>
#include <QPointer>
#include <QPolygonF>
#include <QQuickItem>
#include <QRectF>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include "Clock.h"
#include "HoverPointer.h"

namespace xqt {
class AppContext;
class CanvasInput;
class CanvasView;

/// Registers the QML types of the canvas: `import XournalQt.Canvas` provides `DocumentCanvas`.
void registerQuickTypes();
}  // namespace xqt

class HoverMarkItem;

class DocumentCanvasItem: public QQuickItem {
    Q_OBJECT
    /// The xqt::CanvasView to show (set from C++ through the application controller).
    Q_PROPERTY(QObject* view READ view WRITE setView NOTIFY viewChanged)
    /// Size of the scrollable content and the scroll position (for scroll bars), in logical pixels, along the screen's
    /// axes (the canvas turned by 90°: the view's sideways; at a free angle: none, 0).
    Q_PROPERTY(qreal contentWidth READ contentWidth NOTIFY viewportChanged)
    Q_PROPERTY(qreal contentHeight READ contentHeight NOTIFY viewportChanged)
    Q_PROPERTY(qreal contentX READ contentX NOTIFY viewportChanged)
    Q_PROPERTY(qreal contentY READ contentY NOTIFY viewportChanged)
    /// The view is shown for reading only (the reference beside the document of a tab, CanvasView::setReadingOnly).
    Q_PROPERTY(bool readingOnly READ readingOnly WRITE setReadingOnly NOTIFY readingOnlyChanged)
    /// Reading (qt/docs/features/toolbox.md): a drag or a fling up and down comes to rest on a row of pages, when the
    /// setting snapPages is on (CanvasView::setSnapVertically)
    Q_PROPERTY(bool snapVertically READ snapVertically WRITE setSnapVertically NOTIFY snapVerticallyChanged)
    /// Reading (qt/docs/features/zen.md): taps within this many pixels of the left or right edge that nothing
    /// else takes are edgeTapped (the window turns the page); 0: off (CanvasView::setEdgeTapWidth)
    Q_PROPERTY(qreal edgeTapWidth READ edgeTapWidth WRITE setEdgeTapWidth NOTIFY edgeTapWidthChanged)
    /// The canvas may be turned here (qt/docs/features/canvas-rotation.md; the reference beside the notes may not:
    /// CanvasView::setRotatable)
    Q_PROPERTY(bool rotatable READ rotatable WRITE setRotatable NOTIFY rotatableChanged)
    /// The mouse rests on a formula of a Markdown text that cannot be drawn: why (empty: none), and where it is (item
    /// coordinates). The window shows it as a tool tip.
    Q_PROPERTY(QString mathError READ mathError NOTIFY mathErrorChanged)
    Q_PROPERTY(QRectF mathErrorRect READ mathErrorRect NOTIFY mathErrorChanged)
    /// The link under the mouse or the hovering pen, once it rested on it for a moment (LINK_HOVER_MS): { uri, page,
    /// pdfPage } as CanvasView::LinkTarget has them; empty when there is none. The window shows where it leads in a
    /// status line (qt/docs/features/links.md, "Links with the mouse"). `hoveredLinkPointer`: where the pointer is
    /// (item coordinates), so the line keeps out of its way.
    Q_PROPERTY(QVariantMap hoveredLink READ hoveredLink NOTIFY hoveredLinkChanged)
    Q_PROPERTY(QPointF hoveredLinkPointer READ hoveredLinkPointer NOTIFY hoveredLinkPointerChanged)
    /// Text is being written on the canvas (a text box, Markdown): the emoji picker inserts there.
    Q_PROPERTY(bool textEditing READ textEditing NOTIFY textEditingChanged)
    /// A pen, the mouse or a touch is on the page and the canvas has it (a stroke, a scroll, a pinch): the pills over
    /// the page fade meanwhile (DockPills.qml)
    Q_PROPERTY(bool inking READ inking NOTIFY inkingChanged)
    /// What the text being written is like, for the on-screen keyboard. Qt's Android input takes the keyboard's text
    /// only from a focus object that has this property (as TextInput and TextEdit do): without it every letter is
    /// dropped and only keys like Enter arrive.
    Q_PROPERTY(Qt::InputMethodHints inputMethodHints READ inputMethodHints CONSTANT)
    /// The emoji suggested for the shortcode being typed (":smi"; EmojiCompletion): {emoji, name} each, the one chosen
    /// with Up / Down, and the cursor (item coordinates; empty when there are none).
    Q_PROPERTY(QVariantList emojiCompletions READ emojiCompletions NOTIFY emojiCompletionChanged)
    Q_PROPERTY(int emojiCompletionIndex READ emojiCompletionIndex NOTIFY emojiCompletionChanged)
    Q_PROPERTY(QRectF emojiCompletionRect READ emojiCompletionRect NOTIFY emojiCompletionChanged)
    /// The function of a cell whose brackets the cursor is in, and the cursor (SignatureHint.qml)
    Q_PROPERTY(QVariantMap codeSignature READ codeSignature NOTIFY emojiCompletionChanged)
    Q_PROPERTY(QRectF codeSignatureRect READ codeSignatureRect NOTIFY emojiCompletionChanged)
    /// A sticky note's text is written with the cursor below the note's bottom: where the note is (item coordinates;
    /// empty otherwise). The window says that the text is longer than the note (qt/docs/features/sticky-notes.md).
    Q_PROPERTY(QRectF noteTextHint READ noteTextHint NOTIFY noteTextHintChanged)
    /// Dark pages (qt/docs/features/dark-pages.md): the pages shown dark, their pictures kept, ink in its dark
    /// equivalent. Only what is shown: the document does not change.
    Q_PROPERTY(bool darkPages READ darkPages WRITE setDarkPages NOTIFY darkPagesChanged)
public:
    explicit DocumentCanvasItem(QQuickItem* parent = nullptr);
    ~DocumentCanvasItem() override;

    QObject* view() const;
    void setView(QObject* view);

    bool readingOnly() const { return reading; }
    qreal edgeTapWidth() const { return edgeWidth; }
    void setEdgeTapWidth(qreal px);
    bool snapVertically() const { return verticalSnap; }
    void setSnapVertically(bool on);
    void setReadingOnly(bool on);
    bool rotatable() const { return turnable; }
    void setRotatable(bool on);
    bool darkPages() const { return darkShown; }
    void setDarkPages(bool on);
    /// The last frame turned dark pages dark on the GPU (a shader), not on the CPU (tests)
    Q_INVOKABLE bool darkOnGpuShown() const { return darkOnGpu; }

    QString mathError() const { return mathErrorText; }
    QVariantMap hoveredLink() const { return linkShown; }
    QPointF hoveredLinkPointer() const { return linkPointer; }
    /// How long the pointer rests on a link before its target is shown
    static constexpr int LINK_HOVER_MS = 300;

    bool textEditing() const;
    bool inking() const { return penGrab || mouseGrab || touchSessionOwned; }
    Qt::InputMethodHints inputMethodHints() const { return Qt::ImhMultiLine; }
    QVariantList emojiCompletions() const;
    int emojiCompletionIndex() const;
    QRectF emojiCompletionRect() const;
    QVariantMap codeSignature() const;
    QRectF codeSignatureRect() const;
    QRectF noteTextHint() const;
    /// A suggestion tapped: its emoji goes in place of the shortcode.
    Q_INVOKABLE void chooseEmojiCompletion(int index);
    /// Text (an emoji of the picker) at the cursor of the text being written. False if none is.
    Q_INVOKABLE bool insertText(const QString& text);
    /// The cursor of the text being written scrolled into view, if it is out of it (also by itself when the canvas
    /// becomes shorter while text is written: the soft keyboard came). False if nothing is being written.
    bool showTextCursor();
    QRectF mathErrorRect() const { return mathErrorArea; }

    qreal contentWidth() const;
    qreal contentHeight() const;
    qreal contentX() const;
    qreal contentY() const;
    /// Scroll so that the content position (x, y) is at the top-left corner.
    Q_INVOKABLE void scrollTo(qreal x, qreal y);
    /// Pages the last frame showed by their stand-in, whole or in part (tests)
    Q_INVOKABLE int standInsShown() const { return shownStandIns; }
    /// Most tiles composed and uploaded in one frame so far, and frames that showed a stand-in (tests)
    Q_INVOKABLE int mostTilesInAFrame() const { return mostTiles; }
    Q_INVOKABLE int framesWithStandIns() const { return standInFrames; }
    Q_INVOKABLE void forgetTileCount() {
        mostTiles = 0;
        standInFrames = 0;
    }
    /// What the frames cost so far (tests, benchmarks): the frames, their time in the scene graph sync (composing
    /// and uploading happen there, and the UI thread waits for it), the page tiles composed and the pixels uploaded.
    struct FrameStats {
        qint64 frames = 0;
        qint64 syncNanos = 0;
        qint64 tiles = 0;
        qint64 uploadedPixels = 0;
    };
    FrameStats frameStats() const { return {statFrames, statSyncNanos, statTiles, statPixels}; }
    void forgetFrameStats() { statFrames = statSyncNanos = statTiles = statPixels = 0; }
    /// The setsquare or compass in the last frame (tests): shown or not, the transform of its body (its own
    /// coordinates to the item's), and how many pictures of it this canvas uploaded so far.
    struct GeometryShown {
        bool shown = false;
        QMatrix4x4 body;
        QMatrix4x4 display;
        double scale = 0;  ///< pixels per point of its whole picture
        bool sharpPart = false;  ///< a sharp picture of the part in view over it
        int bodies = 0;
        int displays = 0;
    };
    GeometryShown geometryShown() const { return geometryStats; }
    /// The curtain in the last frame (tests): shown or not, the transform of its own coordinates to the item's, its
    /// black (own coordinates) and how many handles were shown.
    struct CurtainShown {
        bool shown = false;
        QMatrix4x4 body;
        QRectF sheet;  ///< (the spotlight: its hole)
        bool spotlight = false;
        int handles = 0;
        std::vector<QRectF> handleRects;   ///< the round handles' pictures (item coordinates)
        QSize handlePixels;                ///< ... their pixels
        QRectF knob;                       ///< the knob that turns it (item coordinates; empty: none)
        QSize knobPixels;                  ///< its picture's pixels
        double opacity = 1;                ///< how dark its black is (the setting "curtainOpacity", 0 to 1)
    };
    CurtainShown curtainShown() const { return curtainStats; }
    /// The selection's picture in the last frame (tests): shown or not, where (item coordinates), its pixels and the
    /// pixel ratio it was drawn for.
    struct SelectionShown {
        bool shown = false;
        QRectF rect;
        QSize pixels;
        double dpr = 0;
    };
    SelectionShown selectionShown() const { return selectionStats; }
    /// A plugin's preview (CanvasView::setPluginPreview) in the last frame (tests): the same fields
    SelectionShown pluginPreviewShown() const { return previewStats; }
    /// Where a rectangle of page `page` (page points) is in the item (its bounding box: the canvas may be turned);
    /// empty when the page is not laid out. For the preview's frame (qt/docs/features/plugins.md).
    Q_INVOKABLE QRectF pageRectToItem(int page, const QRectF& rect) const;
    /// A point of the item on page `page` (page points; outside the page too)
    Q_INVOKABLE QPointF itemToPage(int page, const QPointF& point) const;
    /// The search's marks drawn in the last frame that drew them (tests), per page: their corners in page points
    /// (four each; a turned quad for handwriting written at an angle).
    std::map<size_t, std::vector<QPolygonF>> searchMarksShown() const;
    /// The pointer the canvas draws itself (tests; qt/docs/features/hover-cursors.md): for a pen the platform shows no
    /// cursor for, and an eraser too big for a cursor. Shown or not, where its middle is (item coordinates), its side
    /// (logical pixels), and the eraser it shows (none: the dot).
    struct HoverMarkShown {
        bool visible = false;
        QPointF center;
        double side = 0;
        std::optional<xqt::hover::EraserMark> eraser;
        QRectF dot;       ///< the dot's picture (item coordinates of the mark; empty: none drawn yet)
        QSize dotPixels;  ///< ... and its pixels
    };
    HoverMarkShown hoverMarkShown() const;

Q_SIGNALS:
    void viewChanged();
    void viewportChanged();
    void readingOnlyChanged();
    void inkingChanged();
    void edgeTapWidthChanged();
    /// Reading: a tap at the left (-1) or the right (+1) edge
    void edgeTapped(int side);
    /// Reading: a finger's tap between the edges, at `pos` (item coordinates); `count` 2: a double tap's second tap
    void middleTapped(QPointF pos, int count);
    /// Reading only: a stroke was tried with a writing tool, let go at `pos` (item coordinates)
    void writingRefused(QPointF pos);
    void snapVerticallyChanged();
    void rotatableChanged();
    void darkPagesChanged();
    void mathErrorChanged();
    void hoveredLinkChanged();
    void hoveredLinkPointerChanged();
    void textEditingChanged();
    void emojiCompletionChanged();
    void noteTextHintChanged();

protected:
    QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData*) override;
    void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;
    void itemChange(ItemChange change, const ItemChangeData& value) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void releaseResources() override;
    // Text tool: keys and input methods (on-screen keyboard) go to the text editor.
    bool event(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void inputMethodEvent(QInputMethodEvent* event) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;

private:
    void updateSearchHits(QSGNode* pageNode, size_t pageIndex, double scale);
    /// The part of a page that a link led to, marked for a moment (CanvasView::markPlace)
    void updatePlaceMark(QSGNode* pageNode, size_t pageIndex, double scale);
    void takeKeyboardFocus();
    void updateSelectionNode(QSGNode* root, double zoom, double dpr);
    void updatePreviewNode(QSGNode* root, double zoom, double dpr);
    void updateGeometryNode(QSGNode* root, double zoom, double dpr);
    void updateCurtainNode(QSGNode* root, double zoom, double dpr);
    bool claims(QPointF scenePos) const;
    /// Another canvas of the window holds the pen, the mouse or the touch (`grab` of that canvas): a stroke that began
    /// there stays there, also where it crosses this canvas.
    bool heldByAnother(bool DocumentCanvasItem::*grab) const;
    /// Another canvas of the process shows this view (while two canvases swap their views).
    bool shownByAnother(const xqt::CanvasView* v) const;
    void updateViewGeometry();
    /// The content's size and the scroll position along a screen axis (0: across, 1: down), for the scroll bars
    std::pair<qreal, qreal> screenContent(int screenAxis) const;
    /// Item (screen) coordinates to the view's and back (the canvas turned: qt/docs/features/canvas-rotation.md; the
    /// same while it is upright)
    QPointF toView(QPointF itemPos) const;
    QRectF toItem(const QRectF& viewRect) const;
    /// The mouse moved without a button: the formula error under it, once it rests (hoverTimer).
    void mouseHovers(QPointF scenePos);
    void setMathError(const QString& error, const QRectF& rect);
    /// The mouse (`mouse`) or the hovering pen is at this place (item coordinates): the link there, if any, is shown
    /// after LINK_HOVER_MS, and the mouse's cursor becomes a pointing hand where a click follows it.
    void linkHovers(QPointF itemPos, Qt::KeyboardModifiers modifiers, bool mouse);
    /// Nothing is hovered any more (left, pressed, the pen went away): the cursor is the tool's again (or the width
    /// handle's, `widthHandle`)
    void endLinkHover(bool widthHandle = false);

    // --- the pointer over the page (qt/docs/features/hover-cursors.md) ---
    /// What the cursor is: the tool's pointer, a pointing hand on a link a click follows, the width handle's arrows
    enum class PointerKind { Tool, Link, WidthHandle };
    enum class PointerSource { Mouse, Pen };
    void setPointerKind(PointerKind kind);
    /// The tool's pointer anew (the setting, the screen's pixel ratio, ...) and whether the canvas draws it itself
    void refreshPointer();
    void applyCursor();
    /// The mouse or the pen (its eraser end: `eraserEnd`) is over the canvas at this place (item coordinates), or not
    /// any more
    void pointerMoved(QPointF itemPos, PointerSource source, bool eraserEnd = false);
    void pointerGone(PointerSource source);
    /// The drawn pointer to where the pointer is (only its position changes: no page is drawn anew)
    void placeHoverMark();
    /// The pen hovers the canvas: the window's cursor (which the platform shows for the pen) is the canvas's, also
    /// when Qt Quick last set it for a control under the mouse. Given back when the pen leaves or the mouse moves.
    void showCursorForPen();
    void giveBackWindowCursor();

    QPointer<xqt::CanvasView> canvasView;
    /// Shared with eventFilter while it handles an event: a tap may open another document, and so replace the view and its
    /// input before the tap is handled to its end.
    std::shared_ptr<xqt::CanvasInput> input;
    QQuickWindow* filteredWindow = nullptr;
    /// The window moved to another screen: 100 % follows that screen's calibration
    QMetaObject::Connection screenConnection;
    bool penGrab = false;
    bool mouseGrab = false;
    bool touchSessionOwned = false;
    bool viewReplaced = false;
    bool reading = false;
    qreal edgeWidth = 0;
    bool verticalSnap = false;
    bool turnable = true;
    bool darkShown = false;
    std::atomic<bool> darkOnGpu{false};
    bool mouseElsewhere = false;  ///< a mouse drag that began outside the canvas (e.g. on a scroll bar)
    xqt::ClockTimer hoverTimer;   ///< the mouse rests (mouseHovers)
    QPointF hoverScenePos;
    bool mouseOverWindow = false;  ///< hoverScenePos is where the mouse is (it did not leave the window)
    QString mathErrorText;
    QRectF mathErrorArea;
    // the link hovered (linkHovers)
    std::pair<const void*, size_t> linkId{nullptr, 0};  ///< the link the pointer is on (null: none)
    bool linkCovered = false;  ///< ... but a control over the canvas is there
    QVariantMap linkPending;   ///< it, to be shown when linkTimer fires
    QVariantMap linkShown;
    QPointF linkPointer;
    xqt::ClockTimer linkTimer;
    /// The clock of hoverTimer and linkTimer: the view's (CanvasView::getClock), as its input's, or the steady one
    xqt::Clock* pointerClock = &xqt::Clock::steady();
    bool linkHoverByMouse = false;
    std::optional<QPointF> linkHoverAt;  ///< where the pointer was last (to look again when the pages move under it)
    // the pointer (refreshPointer)
    PointerKind pointerKind = PointerKind::Tool;
    PointerSource pointerSource = PointerSource::Mouse;
    std::optional<QPointF> pointerPos;  ///< where the pointer of pointerSource is over the canvas
    bool pointerEraserEnd = false;      ///< the pen hovers with its eraser end
    QCursor toolCursor{Qt::CrossCursor};
    QString toolCursorKey;     ///< what toolCursor shows ("dot@<dpr>", "cross", "eraser:<size>:...@<dpr>")
    QString appliedCursorKey;  ///< what the item's cursor shows
    bool markWanted = false;   ///< the canvas draws the pointer (hoverMark) while it is over it
    std::optional<xqt::hover::EraserMark> markEraser;  ///< ... the eraser's outline (none: the dot)
    HoverMarkItem* hoverMark = nullptr;
    std::optional<QCursor> windowCursorBeforePen;  ///< the window's cursor before the pen took it (showCursorForPen)
    QPointer<xqt::AppContext> pointerApp;          ///< whose settings and tools it follows
    std::atomic<int> shownStandIns{0};
    std::atomic<int> mostTiles{0};
    std::atomic<int> standInFrames{0};
    std::atomic<qint64> statFrames{0}, statSyncNanos{0}, statTiles{0}, statPixels{0};
    QPointF lastScroll;  ///< of the last frame (scene graph thread): whether the view is moving
    double lastZoom = 0;
    /// The setsquare or compass: what it was like in the last frame (size, place, zoom, ...), and whether that has not
    /// changed for a moment (then a new size or zoom is drawn anew)
    std::array<double, 10> lastGeometryKey{};
    std::atomic<bool> geometrySettled{false};
    QTimer geometryTimer;
    GeometryShown geometryStats;
    CurtainShown curtainStats;
    SelectionShown selectionStats;
    SelectionShown previewStats;
    std::map<size_t, std::vector<QPolygonF>> searchMarks;  ///< (the scene graph's thread writes it while the UI waits)
};
