/*
 * xournal-qt: a document session shown in a canvas (one per tab).
 *
 * Replaces upstream's GTK XournalView (gui/XournalView.cpp) for the Qt canvas:
 *  - owns one CanvasPage per document page, the page layout and the view controller (zoom/scroll);
 *  - implements the shadow XournalView interface (what reused upstream code reaches via control->getWindow()) and
 *    DocumentListener (pages inserted, deleted, resized, changed);
 *  - is the RasterHost of the page rasters (document, PDF cache, render zoom): visible pages are rendered at the
 *    current zoom (after zoom gestures settle, like upstream); which other pages keep their buffers and which are
 *    rendered in advance is planned by CanvasMemory (planCache, trimTo).
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <atomic>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <QElapsedTimer>
#include <QImage>
#include <QObject>
#include <QVariantMap>
#include <QPointF>
#include <QPolygonF>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QTimer>

#include "gui/Layout.h"
#include "util/Color.h"
#include "gui/XournalView.h"
#include "model/DocumentListener.h"
#include "model/Layer.h"
#include "model/PageRef.h"
#include "render/PageRaster.h"

#include "control/ToolEnums.h"
#include "control/tools/CursorSelectionType.h"
#include "control/zoom/ZoomControl.h"

#include "Clock.h"
#include "DocumentLayout.h"
#include "EmojiCompletion.h"
#include "ViewController.h"
#include "pdf/base/XojPdfPage.h"  // for XojPdfPageSelectionStyle

#include "CurtainLayer.h"
#include "GeometryToolLayer.h"
#include "MixedSelection.h"
#include "ScreenCalibration.h"
#include "session/DocumentSession.h"
#include "session/ElementGroups.h"
#include "session/Comments.h"
#include "session/StickyNote.h"

class EditSelection;
class Image;
class Settings;
class PdfCache;
class PdfElemSelection;

class QKeyEvent;

namespace xqt {

class CanvasPage;
class TimelineReplay;
namespace timeline {
class Timeline;
}
struct LinkSpot;
class DocumentSession;
class PdfPictures;
class TextEditor;
class MarkdownEditor;
class CanvasTextInput;
class RenderService;
class StickyNotes;
class UndoGathering;
namespace md {
struct Style;
}
class MarkdownBoxResize;
class DrawnTextSelection;

class CanvasView final: public QObject, public XournalView, public Layout, public RasterHost, public DocumentListener {
    Q_OBJECT
public:
    explicit CanvasView(DocumentSession& session, QObject* parent = nullptr);
    ~CanvasView() override;

    DocumentSession& getSession() const { return session; }
    RenderService& getRenderService() const { return renderService; }
    ViewController& getViewController() { return viewController; }
    const ViewController& getViewController() const { return viewController; }
    /// The clock the view goes by (Clock.h): its zoom and scrolling, the visibility updates, and the input made for it
    /// afterwards. The steady clock unless a test gives it a ManualClock.
    Clock& getClock() const { return *clock; }
    void setClock(Clock& clock);
    const DocumentLayout& documentLayout() const { return layout; }
    /// Scrolling sideways comes to rest on whole pages (setting "snapPages" of ours, default on)
    static bool snapSetting(Settings& settings);
    /// Two fingers (and the touchpad's rotate gesture) turn the canvas (setting "rotateGesture" of ours, default on;
    /// qt/docs/features/canvas-rotation.md)
    static bool rotateGestureSetting(Settings& settings);
    /// The smallest zoom in percent of 100 % (setting "smallestZoom" of ours, Settings → Display; default 20,
    /// ViewController::SMALLEST_ZOOM_MIN..MAX)
    static int smallestZoomSetting(Settings& settings);
    /// A gesture may turn the canvas now: allowed here and the setting on
    bool rotationGestureAllowed() const;
    /// Snapping up and down too, while the view is read (qt/docs/features/zen.md): with the setting snapPages
    /// a drag or a fling comes to rest on a row of pages
    void setSnapVertically(bool on);
    /// Presenting: one page after the other, each filling the view, a swipe goes one page on; the layout and zoom
    /// from before come back afterwards.
    void setPresenting(bool on);
    bool isPresenting() const { return presenting; }

    size_t pageCount() const { return pages.size(); }
    CanvasPage* getPage(size_t index) const { return pages[index].get(); }
    std::optional<size_t> indexOf(const CanvasPage* page) const;
    /// A text file: where the first line in view is in its text, and how far below the top of the view (points).
    std::pair<size_t, double> textAtTop() const;
    /// Scroll so that this place of the text is `below` the top of the view (points).
    void showTextAt(size_t offset, double below);
    QRectF pageViewRect(size_t index) const;
    /// The middle of a rectangle of a page (page points) is in view.
    bool showsPlace(size_t page, const QRectF& rect) const;
    /// Page under a view position (nullptr between pages).
    CanvasPage* pageAt(QPointF viewPos) const;
    /// The page nearest to a view position (0 when there is none).
    size_t nearestPage(QPointF viewPos) const;
    /// First and last visible page (first > last if none).
    std::pair<size_t, size_t> visiblePages() const;

    void setDevicePixelRatio(double dpr);
    double devicePixelRatio() const { return dpr; }
    /// The screen the view is shown on (and the window's device pixel ratio there): 100 % follows its calibration
    /// (ScreenCalibration.h), also when the calibration changes.
    void setDisplay(const ScreenCalibration::Display& display);
    const ScreenCalibration::Display& display() const { return shownOn; }

    // --- a second view of the same document (qt/self-reference) --------------------------------------------------
    /// The first view of its session (a tab's): its current page is the session's (the page sidebar, the page number
    /// and the models follow it), and it follows the session's requests to show a page or a place (search hits,
    /// undo). A second view (the same document as the reference beside it) has a page of its own and follows nothing.
    bool isPrimary() const;
    /// The page this view is at (the most visible one, or the one pressed): the session's for the primary view.
    size_t currentPageNo() const;
    void setCurrentPageNo(size_t page);
    /// While it lives, reused upstream code acting for this view sees it and its current page (see
    /// DocumentSession::ViewScope): around input and the actions that change the document.
    DocumentSession::ViewScope actingScope(std::optional<size_t> page = std::nullopt);
    /// Exchange the places (page and position) with another view of the same document ("swap" with the same document
    /// as the reference): each keeps its zoom. Both can go back to where they were.
    void swapPlacesWith(CanvasView& other);

    // --- the audience's screen of the presenter view (qt/docs/features/presenter-view.md) ----------------------------
    /// Show what this view shows only for a moment on another view of the same document too, the audience's: a
    /// stroke while it is written, the laser pointer's ink, the curtain and the spotlight (the audience's view never
    /// shows their handles). nullptr: none. Either view may go first.
    void setMirror(CanvasView* audience);
    CanvasView* mirror() const { return mirrorTo; }
    /// The view whose strokes, laser pointer and curtain this one shows (nullptr: none)
    CanvasView* mirroredView() const { return mirrorOf; }

    // --- reading only (the reference beside the document of a tab) ---------------------------------------------
    /// Shown for reading only: every tool but the select tools (elements, PDF text) scrolls, as the hand does; a
    /// selection can be made and copied but not moved, changed or deleted; PDF text is selected, never marked;
    /// taps follow links, they do not switch the check boxes of Markdown tasks; no undo from gestures. Nothing
    /// lands in the document.
    void setReadingOnly(bool on);
    /// Reading (qt/docs/features/zen.md): a tap that nothing else takes (a link, a covering note) within this
    /// many pixels of the view's left or right edge turns the page (edgeTapped); 0: off. Only while reading only.
    void setEdgeTapWidth(double px) { edgeTapWidth = px; }
    /// A tap at `viewPos` that nothing else took: at an edge (setEdgeTapWidth) it is edgeTapped, and true
    bool edgeTap(QPointF viewPos);
    /// A finger's tap that nothing else took, between the edges: middleTapped while reading only with the edge taps on
    /// (`count` 2: the second tap of a double tap, which zooms)
    void middleTap(QPointF viewPos, int count);

    // --- the canvas turned (qt/docs/features/canvas-rotation.md) -----------------------------------------------------
    /// The canvas may be turned (the gesture, Ctrl+[ / Ctrl+]): not while presenting, not in a text file or a text
    /// document of notes (their text runs across the screen), not where the canvas item says no (the reference beside
    /// the notes: setRotatable)
    bool rotationAllowed() const;
    /// Shown where it may be turned (the canvas item: the reference beside the notes may not). Not: upright again.
    void setRotatable(bool on);
    /// Turn the canvas by `degrees` (a step: from a free angle to the next multiple), about the middle. False: not
    /// allowed here.
    bool rotateCanvasBy(double degrees);
    /// Upright again (the double tap, the fits, the chip): about a point of the screen, or the middle
    void resetRotation(std::optional<QPointF> screenAnchor = std::nullopt);
    bool isReadingOnly() const { return readingOnly || replaying; }
    /// The pages are a review copy of a Typst document whose source is open beside them (qt/docs/features/typst.md,
    /// "Review"): a tap that no tool takes (the hand, Ctrl + click) goes to the source, as on the pages of a .typ
    void setSourceLinked(bool on) { sourceLinked = on; }
    /// A text file (a .md, a .txt) shown for reading only: a page's text is one element there, so nothing selects
    /// elements (lifted out of its page, the text would be missing from the file for as long); the select tools are the
    /// hand. Its text is selected as PDF text is, to copy it (textSelection)
    bool readsTextFile() const;
    /// A byte of a text file's text is in view, scrolled to if it is not.
    void keepTextInView(size_t offset);
    /// The byte of a text file's text drawn nearest to a point of the page.
    std::optional<size_t> textOffsetAt(size_t page, QPointF at) const;
    /// Show the Markdown file as its source, or formatted again (MarkdownFile::showSource): the same part of the text
    /// stays in view, and the cursor where it is in it.
    void showTextSource(bool source);

    // --- the replay of the timeline (qt/docs/features/timeline.md, "Replay") -----------------------------------------
    /// Shows the document as of bar time `at` of `timeline` (built from this view's document), read-only, until
    /// endReplay. The selection and text editing end first.
    void startReplay(std::shared_ptr<const timeline::Timeline> timeline, int64_t at);
    /// Shows the document as of bar time `t`
    void seekReplay(int64_t t);
    /// The pages' pictures catch up with the replay (it paused)
    void settleReplay();
    /// The whole document again, as it is
    void endReplay();
    /// The replay shown (nullptr: none)
    const TimelineReplay* replay() const { return replayState.get(); }
    /// The element shown at a point of the view while replaying: the bar time it began (nullopt: none there)
    std::optional<int64_t> replayTimeAt(QPointF viewPos) const;
    std::shared_ptr<const render::ElementFilter> rasterFilter() const override;

    // --- memory (CanvasMemory) --------------------------------------------------------------------------------
    /// Shown in a window (DocumentCanvasItem): scrolling in it makes it the current view of CanvasMemory.
    void setShown(bool shown);
    bool isShown() const { return shown; }
    /// Bytes of the rendered page buffers
    qint64 bufferBytes() const;
    /// The current view: keep the visible pages and, within `share` bytes, 35 % before and 65 % after them; render
    /// those in advance; release the others. Returns the bytes planned.
    qint64 planCache(qint64 share);
    /// A view in the background: release the pages farthest from its current page until it holds at most
    /// `allowed` bytes. Returns what it holds then.
    qint64 trimTo(qint64 allowed);
    /// How often the visible pages were looked at (tests: scroll changes are collected)
    quint64 visibilityUpdates() const { return visibilityCount; }
    /// How long scroll changes are collected before the visible pages are looked at (ms; tests)
    void setVisibilityDelay(int ms) { visibilityDelay = ms; }
    /// A page was rendered whole (CanvasPage): one outside the window of the last plan that is not in view any more
    /// (its render was asked for before that plan, the reader went on meanwhile) asks for a new plan. So does every
    /// page of a view that was last trimmed (trimTo): what it holds was counted when it was trimmed, a render that
    /// lands later (in advance, asked for while it was the current view) is more than that.
    void pageRendered(const CanvasPage* page);
    /// Pages from `first` to `last` keep their buffers (the window of the last planCache; tests)
    std::pair<size_t, size_t> cacheWindow() const { return window; }

    /// Who knows the documents offered after "[[" in a Markdown text (LinkSuggestion.h)
    void setLinkSource(LinkSource source) { linkSource = std::move(source); }

    /// A small picture of a page drawn in advance (PageSketches), shown until the page is rendered; null: none.
    /// Nothing is rendered for it: a page is rendered sharp straight away.
    void setStandInSource(std::function<QImage(size_t page)> source) { standInSource = std::move(source); }
    QImage standIn(size_t page) const { return standInSource ? standInSource(page) : QImage(); }
    /// The pictures of the PDF's pages (dark pages keep them: PagePictures.h); made when first asked for
    PdfPictures& pdfPictures();
    /// Stand-ins came: pages without a buffer show them
    void standInsChanged() { Q_EMIT updateRequested(); }

    // --- XournalView (shadow) ---------------------------------------------------------------------------------
    size_t getCurrentPage() const override;
    void layerChanged(size_t page) override;
    void recreatePdfCache() override;
    /// `rerender`: every page is drawn again (the PDF may look different); else the pages keep their pictures and only
    /// those that show a PDF page the old PDF did not have are drawn (pasted pages joined the merged PDF).
    void replacePdfCache(bool rerender);

    // --- RasterHost (rasterParams is called from render threads) -----------------------------------------------
    Document* rasterDocument() const override;
    std::shared_ptr<PdfCache> rasterPdfCache(bool background) const override;
    XojPdfPageSPtr rasterPendingPdfPage(size_t number) const override;
    RasterParams rasterParams() const override;
    /// The view's rectangle on a page (page coordinates; beside the page when it is out of view)
    xoj::util::Rectangle<double> viewOnPage(size_t index) const;
    void rasterUpdated(PageRaster* raster, std::optional<xoj::util::Rectangle<double>> area) override;

    // --- DocumentListener -------------------------------------------------------------------------------------
    void documentChanged(DocumentChangeType type) override;
    void pageSizeChanged(size_t page) override;
    void pageChanged(size_t page) override;
    void pageInserted(size_t page) override;
    void pageDeleted(size_t page) override;
    void pageSelected(size_t page) override;

    // XournalView: the selection (port of upstream XournalView's selection handling). The view owns it; while it
    // exists, the selected elements are out of their layer (upstream's EditSelection).
    EditSelection* getSelection() const override { return selection.get(); }
    void setSelection(EditSelection* selection) override;
    void clearSelection() override;
    void deleteSelection(EditSelection* sel = nullptr) override;
    void repaintSelection(bool evenWithoutSelection = false) override;
    double getZoom() const override;
    XournalppCursor* getCursor() const override;
    Control* getControl() const override;
    Layout* getLayout() const override { return const_cast<CanvasView*>(this); }
    void ensureRectIsVisible(int x, int y, int width, int height) override;
    /// Revision of the selection's look (changes, moves): the canvas item redraws it.
    quint64 selectionRevision() const { return selectionRev; }
    ZoomControl* getZoomControl() { return &zoomControl; }

    // --- selection actions (ports of upstream Control / ClipboardHandler) ---
    /// Put the selection on the clipboard (upstream's "application/xournal" data, and the text of text elements).
    bool copySelection();
    bool cutSelection();
    /// Paste the elements in the clipboard as a new selection. `viewPos`: where it goes (else the middle of the visible
    /// part of the current page).
    bool pasteElements(std::optional<QPointF> viewPos = std::nullopt);
    /// Text from the clipboard as a text element.
    bool pasteText(const QString& content, std::optional<QPointF> viewPos = std::nullopt);
    /// A copied link (links::MIME, "Copy link") pasted on the page: a link marker, a small Markdown text box in the
    /// page's Markdown layer holding "[🔗 title](link)" (relative to this document; readable in Xournal++). With
    /// elements selected, it goes next to them (at their top right: "this sketch links to …"); else where it was
    /// pasted, or in the middle of the visible part of the current page. One undo step (a Markdown layer made for it
    /// is one more). False when the clipboard holds no link.
    bool pasteLinkMarker(std::optional<QPointF> viewPos = std::nullopt);
    /// Select everything on the active layer of the current page (Control::selectAllOnPage).
    void selectAllOnPage();
    /// Insert an image (file contents: PNG, JPEG, ...) on the current page, in the middle of its visible part and
    /// fitted into it, as a selection to move or resize (port of ImageHandler::addImageToDocument). False if the data
    /// is not an image. Into a sticky note when one is selected or lies there (`viewPos`: where it was pasted, else the
    /// middle of the visible part), fitted into the note (qt/docs/features/sticky-notes.md, "Notes as containers").
    /// `size`: its size on the page (points; a snip: the size it had on its page), else its pixels' (each a point).
    /// `inserted`: the image made.
    bool insertImage(const QByteArray& data, std::optional<QPointF> viewPos = std::nullopt,
                     std::optional<QSizeF> size = std::nullopt, const Image** inserted = nullptr);

    // --- the snip tool (Snip.h, qt/docs/features/snip.md) ---
    /// A snip dragged on a page: the picture of what `outline` encloses (page coordinates: a rectangle's corners or
    /// a lasso; `rectangle`: its bounds, else cut to its shape) is drawn off the UI thread, then `snipped`. False:
    /// nothing of the page in it, or a snip is still being drawn.
    bool snip(CanvasPage& page, const std::vector<xoj::util::Point<double>>& outline, bool rectangle);
    /// The tool "Copy handwriting as text" (Snip.h, snip::Purpose::InkText) swept over a page: its path (page
    /// coordinates; `tapped`: a tap, its first point) goes to the app (inkSwept), which reads the words there. False:
    /// not a page of this view.
    bool inkSweep(CanvasPage& page, const std::vector<xoj::util::Point<double>>& path, bool tapped);

    // --- stickers (qt/docs/features/stickers.md) ---
    /// What is selected, as a sticker's content: copies of the elements and notes (an element selection, several
    /// notes with elements, one selected note) where they are, their page, its paper, whether the page shows a PDF
    /// page or a picture (a picture of it can go with the sticker), and the lasso the selection was made with while
    /// the content still lies inside it. Nothing: nothing is selected.
    struct StickerSource {
        sticky::Group content;
        PageRef page;
        Color paper{};
        bool pictureOffered = false;
        std::vector<xoj::util::Point<double>> outline;
    };
    std::optional<StickerSource> stickerSource() const;
    /// Write a sticker of `source` into `target` (.xopp) off the UI thread, with the picture of the page's background
    /// behind it (`withPicture`: cut to the lasso). Then `done` on this thread: the error ("": written) and the
    /// sticker as the clipboard holds it. Not called when the view goes first (it waits for the work). False: another
    /// sticker is still being written.
    bool saveSticker(std::shared_ptr<StickerSource> source, bool withPicture, fs::path target,
                     std::function<void(const QString& error, const std::string& bytes)> done);
    /// A sticker (its content in the clipboard's format of notes and elements) pasted on the current page: in the
    /// middle of the visible part, at its size (made smaller only when it is larger than the page), selected, one undo
    /// step. False: read-only, or nothing to paste.
    bool pasteSticker(const std::string& bytes);
    /// A sticker's file read off the UI thread, then `done` on this thread: the error ("": read), its content (a .xopp:
    /// in the clipboard's format of notes and elements; a picture: the file's bytes) and whether it is a picture. Not
    /// called when the view goes first (it waits for the work). False: a sticker is still being read or written.
    /// `colour`: its ink and texts in that colour (a built-in sticker in the pen's colour).
    bool loadSticker(fs::path file, std::function<void(const QString& error, const std::string& bytes, bool picture)> done,
                     std::optional<Color> colour = std::nullopt);
    // --- groups (qt/docs/features/groups.md) ---
    /// What the selected elements can do with groups (nothing in a view for reading or a read-only document). Grouping
    /// takes elements of one layer.
    groups::State groupState() const;
    /// The selected elements become one group (Ctrl+G), or leave their groups (Ctrl+Shift+G): one undo step each.
    /// False: nothing done.
    bool groupSelection();
    bool ungroupSelection();

    /// The rectangle or lasso of a select tool let go on a page (CanvasPage): a lasso's shape, else nothing
    void selectedWith(const PageRef& page, std::vector<xoj::util::Point<double>> lasso);
    /// A picture pasted from a snip (snip::Source) with a link to where it came from: the link is offered
    /// (snipLinkOffered). `image`: the image element made; `markdown`: or the picture's Markdown in the text being
    /// written.
    void offerSnipLink(const QString& title, const QString& link, const Image* image, const PageRef& page,
                       const std::string& markdown = {});
    /// Add the link offered: a link marker under the picture (as "Copy link" pasted, qt/docs/features/links.md), or in
    /// the Markdown being written a Markdown link after the picture's. False: the picture (or the text) is gone.
    bool addSnipLink();
    /// Where the mouse rests on this view's canvas (view coordinates; nothing: not over the canvas), asked by a paste
    /// with the keys: over a sticky note it goes into the note. Set by the canvas item that shows the view.
    void setMousePointerSource(std::function<std::optional<QPointF>()> source) { mousePointer = std::move(source); }

    // --- PDF links ---
    struct LinkTarget {
        QString uri;      ///< external link, or
        int page = -1;    ///< page of this document (-1: none)
        int pdfPage = -1; ///< the PDF page the link points to (also when the document has no page for it)
        QRectF viewRect;  ///< the link area in view coordinates
    };
    /// The PDF link under a view position, if any.
    std::optional<LinkTarget> linkAt(QPointF viewPos) const;
    /// A tap (finger, or pen/mouse with the hand or a select tool) at a view position: shows a link there.
    bool tapAt(QPointF viewPos);
    /// Two taps in the same spot: zoom in on what was tapped (the column of text, if the page has columns), or,
    /// when the page is zoomed in already, back to the whole page. A middle click of the mouse does the same.
    void doubleTapAt(QPointF viewPos);
    /// A web address in a text element under this point (nothing if there is none).
    std::optional<LinkTarget> textLinkAt(QPointF viewPos) const;
    /// A link under the mouse or the hovering pen (qt/docs/features/links.md, "The mouse and hovering"): from the links
    /// each page keeps (CanvasPage::linkSpots, looked for once per page and change), so it is cheap enough for every
    /// move. The same links a tap finds (texts first, then the PDF's).
    struct LinkHover {
        LinkTarget target;
        /// It lies in the text being written (a Markdown text, a text box, a text file): a click puts the cursor
        /// there, Ctrl + click follows it
        bool editing = false;
        /// Which link it is (the same while the pointer stays on it)
        std::pair<const void*, size_t> id{nullptr, 0};
    };
    std::optional<LinkHover> hoverLinkAt(QPointF viewPos);
    /// Follow the link under a view position as a tap does (linkTapped). False when there is none.
    bool followLinkAt(QPointF viewPos);
    /// How many times the links of a page were looked for (the PDF's links, the texts): tests count them.
    int linkLookups() const { return linkSearches; }
    /// A formula of a Markdown text under this point that cannot be drawn (shown as its source): why, and where it
    /// is (view coordinates).
    struct MathError {
        QString error;
        QRectF viewRect;
    };
    std::optional<MathError> mathErrorAt(QPointF viewPos) const;
    /// The column of text around a point of a PDF page (nothing when the page has none there).
    std::optional<QRectF> textColumnAt(size_t page, QPointF pagePoint) const;

    // --- PDF text (PDF text tools; port of upstream's PdfElemSelection use and PdfFloatingToolbox) ---
    // In a text file for reading only (readsTextFile) all of this is about the text it shows: DrawnTextSelection.
    enum class PdfTextMode { Highlight, Underline, Strikethrough, Select };
    void setPdfTextMode(PdfTextMode mode) { pdfTextMode = mode; }
    /// Color of highlights (none: the highlighter's color, as upstream)
    void setPdfHighlightColor(std::optional<Color> c) { pdfHighlightColor = c; }
    /// Select the word of the PDF under this point (or its whole line), as a long press does on a phone.
    /// Returns false when there is no PDF text there.
    bool selectPdfTextAt(QPointF viewPos, bool wholeLine);
    /// Select the PDF text from one point to another, of the page under `from` (a mouse drag while reading).
    bool selectPdfTextBetween(QPointF from, QPointF to);
    /// The last contextRequested came from the mouse's right button while reading (its left button selects text
    /// then: the right one only opens the menu, it does not select the word as a long press does)
    bool contextOnlyMenu = false;
    /// Drag one end of the PDF text selection to another place (the other end stays).
    bool dragPdfSelection(QPointF viewPos, bool startEnd);
    /// The two ends of the selection in view coordinates (for the handles); empty when nothing is selected.
    QRectF pdfSelectionEnds() const;
    /// Is this place (view coordinates) on the selected PDF text? (A press somewhere else unselects it.)
    bool pdfTextSelectionContains(QPointF viewPos) const;
    /// All of the selected text in view coordinates (for the actions beside it); empty when nothing is selected.
    /// It moves with the page, so it has to be read again whenever the view scrolls or zooms.
    QRectF pdfSelectionBox() const;
    /// Bring the selected text back into view (it may be far away after scrolling).
    void scrollToPdfSelection();
    /// The selected PDF text ("" if none).
    std::string selectedPdfText() const;
    /// The selected text for the look-up actions (qt/docs/features/citations.md): the selected PDF text, else the
    /// selection of the text being written (a Markdown box, a text element, a .md). "": none.
    QString selectedText() const;
    /// The canvas page showing this page of the document (none: not shown).
    CanvasPage* canvasPageOf(const XojPage* page) const;
    /// Draw the marks of the setsquare's scale onto its page, every `spacingCm`, with the pen's color and width (one
    /// step to undo). False when there is no setsquare out.
    bool drawGeometryMarks(double spacingCm);
    /// The sticky notes of this view: placing, the selected note, peeking, hiding (qt/docs/features/sticky-notes.md)
    StickyNotes& notes() const { return *stickyNotes; }
    /// A selection of several notes, or of notes with elements of the page (qt/docs/features/sticky-notes.md, "Several
    /// notes at once")
    MixedSelection& mixed() const { return *mixedSelection; }
    /// Anything selected: elements, a note, several notes (with elements)
    bool hasAnySelection() const;
    /// Select notes and elements of a page (anything selected before ends): one note alone is the note's selection
    /// (its pill), elements of one layer alone an ordinary selection of elements, else a MixedSelection.
    void selectTogether(CanvasPage& page, std::vector<Layer*> notes, std::vector<MixedSelection::Item> items);
    /// Ctrl (or Shift) and a select tool on a note or an element of a page: it joins what is selected there, or
    /// leaves it (a selection on another page ends).
    void toggleSelected(CanvasPage& page, Layer* note, Element* element);
    /// What is selected on a page as notes and elements (the selection ends: elements selected go back into their
    /// layer); nothing when the selection is elsewhere, or elements inside a note are selected.
    std::pair<std::vector<Layer*>, std::vector<MixedSelection::Item>> takeSelected(CanvasPage& page);
    /// The page what is selected is on (nullptr: nothing selected)
    CanvasPage* selectionPage() const;
    /// How many things are selected: notes and elements (0: nothing)
    int selectedCount() const;

    // --- "Select more" (qt/touch-multiselect; qt/docs/features/sticky-notes.md, "Several notes at once") -------------
    // The touch way of Ctrl + click: while it is on, a tap (finger, pen, mouse) on a note or an element adds it to the
    // selection or takes it away (toggleAt), a tap on empty paper does nothing, a drag on the selection moves it and a
    // rectangle or lasso beside it adds what it encloses. It ends with the selection, when the tool changes, when a
    // tap goes to another page, and when it is switched off.
    /// Can it be switched on: the rectangle or lasso select tool, and a selection that more can join (notes, elements
    /// of the page; not elements inside a note), in a view that is written in
    bool canSelectMore() const;
    /// The tool and the view offer it (the rectangle or lasso select tool, a view that is written in), whatever is
    /// selected (the pills show its button then, enabled when canSelectMore)
    bool offersSelectMore() const;
    bool selectingMore() const { return selectMore; }
    void setSelectingMore(bool on);
    /// Select more: what is at this place (page coordinates of `page`) joins the selection, or leaves it. On another
    /// page than the selection, select more ends and what is there is selected alone. False: nothing there.
    bool toggleAt(CanvasPage& page, double x, double y);
    /// The same at a place of the view (view coordinates)
    bool toggleAt(QPointF viewPos);
    /// The drag of the selection that started now is a move (a tap on it toggles what is there when select more is
    /// on): elements, a note, several notes
    bool movingSelection() const;
    /// The handle that sets the width of a Markdown text box (written on the page, or selected)
    MarkdownBoxResize& boxResize() const { return *boxResizer; }
    /// The setsquare / compass on the canvas.
    GeometryToolLayer& geometryTool() { return geometry; }
    const GeometryToolLayer& geometryTool() const { return geometry; }
    /// The curtain over part of the page (teaching, presenting; only on the screen).
    CurtainLayer& curtain() { return curtainLayer; }
    const CurtainLayer& curtain() const { return curtainLayer; }
    void pdfTextPress(CanvasPage& page, double x, double y);
    /// The play tool (upstream's TOOL_PLAY_OBJECT) tapped here: ink with a recording near it is played
    /// (playRequested; qt/docs/features/audio.md). False if none is near.
    bool playAt(CanvasPage& page, double x, double y);
    void pdfTextMove(CanvasPage& page, double x, double y);
    void pdfTextRelease(CanvasPage& page);
    /// Finish a PDF text selection with this style (tells the UI about it, or marks it right away).
    /// `mark`: with a marking tool the text is marked right away (the tools do that; a long press only selects).
    bool finishPdfSelection(CanvasPage& page, XojPdfPageSelectionStyle style, bool mark = true);
    /// The selected PDF text: mark it (strokes over the text, one undo step) / copy it / drop the selection.
    bool markPdfText(PdfTextMode mode);

    // --- comments on marks (CanvasComments.cpp; qt/docs/features/comments.md) ----------------------------------------
    enum class MarkHit { None, Mark, Commented };
    /// The mark of the highlighter (or of the PDF text tool) at a place of the view; remembered for commentOnMark.
    MarkHit markAt(QPointF viewPos);
    /// A tap at a place: on a card or a commented mark, the card is selected; on another mark a comment is offered
    /// (commentOffered). False: none there, or nothing may be written here.
    bool offerComment(QPointF viewPos);
    /// Comment on the mark found last (one that has a comment: its card is selected, `write`: written on)
    bool commentOnMark(bool write = true);
    /// Highlight the selected PDF text for a comment on it (the mark is the comment's own)
    bool commentSelectedText();
    /// The selected note, if it is a comment's card
    std::optional<comments::Ref> selectedComment() const;
    enum class CommentChange { Resolve, Reopen, Delete };
    /// One undo step for all. Returns how many changed.
    size_t changeComments(const std::vector<comments::Ref>& refs, CommentChange change);
    // --- what is sent to a collection (qt/docs/features/collections.md; CanvasCollect.cpp) -------------------------------
    struct Taken {
        enum class What {
            Text,     ///< a text (`text`)
            Mark,     ///< a mark: the text below it, or a picture where there is none
            Picture,  ///< a picture of `area`
        };
        What what = What::Text;
        size_t page = 0;
        QRectF area;      ///< page points
        QString text;
        QString comment;  ///< a mark's comment (its id on the page; empty: none)
        Color bar{};
    };
    /// The selected text, which is highlighted where the document may be changed (a step on its undo stack)
    std::optional<Taken> takeSelectedText();
    /// The mark found last (markAt), or that of the selected comment
    std::optional<Taken> takeMark(bool selectedComment = false);
    /// The selected elements (put back on their page, no longer selected)
    std::optional<Taken> takeSelection();
    /// What the selected text is highlighted in
    Color highlightColor() const;
    /// How far beside a thin mark (an underline) a tap still means it (view pixels)
    static constexpr double MARK_REACH_PX = 6;

    /// A press begins (CanvasInput): beside a new card with nothing on it, that card goes
    void pressBegins(QPointF viewPos);
    void pressEnds() { pressOnComment = false; }
    /// The text on a card reaches down to here (MarkdownEditor): the card grows. True if it did.
    bool growComment(double bottom);
    bool copyPdfText();
    void clearPdfTextSelection();
    /// The text or the pages of a text file changed: what is selected of it is no more (DrawnTextSelection).
    void textFileChanged();
    bool hasPdfTextSelection() const;

    // --- navigation history: jumps (links, page grid, sidebar) can be gone back and forth, like a browser ---
    /// Go to a page and remember where the view was.
    void jumpToPage(size_t page);
    /// The same, showing this part of the page (page points), e.g. an annotation of the Annotations panel.
    void jumpToRect(size_t page, QRectF rect);
    /// The same, with `top` (page points) a little below the top of the view: a heading.
    void jumpToHeading(size_t page, double top);
    /// Show a page, or this part of it (page points; null: the page), with no place to go back to: where a link from
    /// another document leads (the way back is the link's own).
    void showPlace(size_t page, const QRectF& rect);
    /// Mark a part of a page (page points) for a moment: what a link leads to. Drawn by the canvas item over the page;
    /// never part of the document, its pictures or exports. The time begins anew until the page is drawn.
    void markPlace(size_t page, const QRectF& rect);
    struct PlaceMark {
        PageRef page;
        QRectF rect;
        quint64 revision = 0;  ///< another one with each mark
    };
    /// The mark shown now
    const std::optional<PlaceMark>& placeMark() const { return shownMark; }
    static constexpr int PLACE_MARK_MS = 2000;
    bool canGoBack() const { return !backStack.empty(); }
    /// How many places Back can go to in this view (a link from another document came in at this depth).
    size_t backDepth() const { return backStack.size(); }
    bool canGoForward() const { return !forwardStack.empty(); }
    bool navigateBack();
    bool navigateForward();
    void clearNavigation();

    // --- text tool (port of XojPageView::startText / XournalView::endTextAllPages): one editor per view ---
    TextEditor* getTextEditor() const { return textEditor.get(); }
    MarkdownEditor* getMarkdownEditor() const { return markdownEditor.get(); }
    /// The text being typed on the canvas: a text box or Markdown (nullptr: none).
    CanvasTextInput* getTextInput() const;
    /// Write Markdown on the page (formatted while typing): the page's text, or the text box at (x, y) (a new one
    /// there if none).
    void startMarkdown(size_t page, bool pageText, double x, double y);
    /// A tap with the text tool at a page position (points).
    void startText(CanvasPage& page, double x, double y);

    // --- a text file edited (DocumentSession::setTextFile, qt/docs/features/md-editor.md) ---
    /// The document is a text file that is edited here (not for reading only): every press with the pen or the mouse
    /// puts the cursor into its text (whatever the tool), a drag selects; a finger scrolls, and its tap puts the
    /// cursor there too.
    bool textMode() const;
    /// The font size of the Markdown being written when none was chosen for it (a comment's is smaller)
    double normalMarkdownSize() const;
    /// A press in text mode (page coordinates): the cursor goes there (the editor starts if needed).
    void textPress(CanvasPage& page, double x, double y);
    /// A text document of notes (qt/docs/features/md-pdf.md: page 1 starts the page's Markdown text) that may be
    /// written in: typing goes into its text, the tools stay as they are (the pen writes ink).
    bool typesIntoFlow() const;
    /// Text mode (or a text document of notes) and no cursor yet: the editor starts at the top of the current page
    /// (keys typed go there; a text document of notes: at the end of what the page holds of its text, as the writing
    /// button starts it, or at the end of its text when the page in view is after it). True if there is an editor now.
    bool ensureTextEditor();
    void endTextEditing();
    /// A key for the text being written (the canvas item's keys): the emoji list first (EmojiCompletion), then the
    /// editor. Returns false if it is not for them; `finish`: Escape ended the writing.
    bool textKeyPressed(const QKeyEvent* e, bool& finish);
    /// The emoji suggested for the shortcode being typed (EmojiCompletion.h); emojiCompletionChanged when they
    /// change.
    const EmojiCompletion& emojiCompletion() const { return completion; }
    /// The function of a cell whose brackets the cursor is in (CanvasTextInput::signature); emojiCompletionChanged too
    const QVariantMap& codeSignature() const { return signature; }
    /// The text or its cursor may have changed: the suggestions follow.
    void refreshEmojiCompletion();
    /// A suggestion tapped: it goes in place of the shortcode.
    void chooseEmojiCompletion(int index);
    /// An emoji (the picker) at the cursor of the text being written, in place of its selection. False if nothing is
    /// being written.
    bool insertAtTextCursor(const std::string& text);
    /// The cursor of the text being written scrolled into view (with a little room around it), if it is out of it:
    /// the view became shorter (the soft keyboard came, qt/docs/features/adaptive-layout.md "The soft keyboard"), or a
    /// text editor that does not follow its cursor itself moved it. False if nothing is being written.
    bool scrollToTextCursor();
    /// Whether the page's Markdown text (the box at its margins) is at a point (page coordinates).
    bool markdownBoxAt(CanvasPage& page, double x, double y) const;
    /// Write the selected sticky note's Markdown text (the note's pill: "Text"): started, or edited with the cursor at
    /// its end. False: no note selected (or a covering one).
    bool writeNoteText();
    /// A sticky note's text being written with the cursor below the note's bottom: where the note is (view
    /// coordinates), for the hint that the text is longer than the note; empty otherwise. Changes with
    /// markdownCursorChanged (and when the view scrolls or zooms).
    QRectF noteTextHintBox() const;
    /// A check-box stamp for a handwritten to-do (TodoStamp.h): its check box at this point of page `pNr` (page
    /// coordinates). Undoable. False if there is no such page.
    bool addTodoStamp(size_t pNr, QPointF onPage);

    // --- the preview of a plugin's live dialog (qt/docs/features/plugins.md, "Dialogs") ---------------------------
    /// Elements drawn over a page as they would be inserted, not part of the document (the canvas item draws them
    /// above the page, under the selection); replaces the preview before. `page` out of range: none.
    struct PluginPreview {
        size_t page = 0;
        std::vector<ElementPtr> elements;
        quint64 revision = 0;  ///< changes with every new preview
    };
    void setPluginPreview(size_t page, std::vector<ElementPtr> elements);
    void clearPluginPreview();
    const PluginPreview& pluginPreview() const { return preview; }
    /// A tap on the check box of a task in a Markdown text (page coordinates): it is switched, one undo step.
    bool toggleMarkdownCheckBox(CanvasPage& page, double x, double y);
    /// New texts of the text tool: Markdown text boxes of this size (an ordinary text already on the page is edited
    /// as it is). `inPanel`: they are edited in the editor beside the page (markdownBoxRequested), else on the page.
    void setMarkdownText(double size, bool inPanel);

    // --- selections of Markdown texts ------------------------------------------------------------------------------
    // Markdown texts are in the page's layer "Markdown", which is not the selected layer (the pen writes into
    // another one). A selection of them is made in that layer; it is the selected layer only while the selection
    // exists, also on pages the selection is moved to (the selection is dropped into the selected layer there).
    /// Select the page's Markdown layer for a selection of its texts. Returns the layer selected before (nothing:
    /// the page has no visible Markdown layer, or it is selected already).
    std::optional<Layer::Index> selectMarkdownLayer(const PageRef& page);
    /// Select a layer again (a selection of Markdown texts did not come about).
    void restoreSelectedLayer(const PageRef& page, Layer::Index layer);
    /// Whether the layer (1-based) of the page is its Markdown layer.
    bool isMarkdownLayer(const PageRef& page, Layer::Index layer) const;
    /// The selection just set is of Markdown texts from `page`, whose selected layer was `before`.
    void markdownSelectionMade(const PageRef& page, Layer::Index before);
    /// The selection just set is of elements in the sticky note `note` (its own, or pasted or inserted into it): the
    /// note is the page's selected layer while it lives (they are dropped there; sticky::holdLayer), `before` again
    /// after (qt/docs/features/sticky-notes.md, "Selecting in a note").
    void noteSelectionMade(const PageRef& page, Layer::Index before, Layer* note);
    /// Make a note the page's selected layer for a selection in it; returns the layer selected before
    Layer::Index selectNoteLayer(const PageRef& page, const Layer* note);
    /// A drag of the selection begins (a press on it: `type`, move or a handle) and ends. At the end of a move the
    /// sticky note under the middle of the selection takes it, or the page when there is none: the move and the
    /// change of layer are one undo step. endSelectionDrag ends the drag in place of EditSelection::mouseUp.
    void selectionDragStarts(CursorSelectionType type);
    void endSelectionDrag();

    // Layout (upstream gui/Layout, content pixels)
    XojPageView* getPageViewAt(int x, int y) const override;
    int getTotalPixelWidth() const override;
    int getTotalPixelHeight() const override;
    xoj::util::Rectangle<double> getVisibleRect() override;
    void scrollRelative(double x, double y) override;

Q_SIGNALS:
    /// Something visible changed: the canvas item should repaint.
    void updateRequested();
    /// The play tool found ink tied to the recording `name` at the moment `ts` (ms; playAt)
    void playRequested(const QString& name, qint64 ts);
    /// While replaying, an element was tapped: the bar time it began (ms)
    void replayTapped(qint64 at);
    /// Reading: a tap at the left (-1) or the right (+1) edge (setEdgeTapWidth)
    void edgeTapped(int side);
    /// Reading: a finger's tap in the middle (middleTap; the window's read only in Zen opens its pill)
    void middleTapped(QPointF viewPos, int count);
    /// The pages of a Typst file were tapped or clicked (no link there): the page and the place on it, in page points
    void typesetTapped(int page, QPointF at);
    /// Reading only: a stroke was tried with a tool that writes (released at `viewPos`); the window says once that
    /// the page is read only (qt/docs/features/zen.md)
    void writingRefused(QPointF viewPos);
    /// The set or geometry of pages changed.
    void pagesChanged();
    /// A selection was made or cleared.
    void selectionChanged(bool hasSelection);
    /// A sticky note was selected or unselected, or the selected one changed (color, cover).
    void noteSelectionChanged();
    /// "Select more" was switched on or off (selectingMore())
    void selectMoreChanged();
    /// Sticky notes came, went, were hidden or shown.
    void notesChanged();
    /// Text editing started or ended (keyboard / input method for the canvas).
    void textEditingChanged(bool editing);
    /// The Markdown being written changed, or its cursor moved (the formatting bar shows what is at the cursor).
    void markdownCursorChanged();
    /// The Markdown being written is about to be done (getMarkdownEditor() is still there).
    void markdownEnds();
    /// The undo or redo steps of the Markdown being written changed (MarkdownEditor::canUndo / canRedo): the undo
    /// and redo buttons follow them.
    void markdownUndoChanged();
    /// A long press with a finger, or a right click: the UI shows what can be done here (paste, ...). Screen
    /// coordinates (the canvas item's: the canvas may be turned, qt/docs/features/canvas-rotation.md), as for the
    /// signals below.
    void contextRequested(QPointF viewPos);
    /// A mark was tapped again: a comment on it is offered (screen coordinates; commentOnMark)
    void commentOffered(QPointF viewPos);
    /// The emoji suggestions for a shortcode being typed were shown, changed or closed (emojiCompletion()).
    void emojiCompletionChanged();
    /// The text tool tapped the Markdown box of a page (0-based): the UI opens its editor.
    void markdownRequested(int page);
    /// The text tool tapped a Markdown text box, or a place for a new one (page coordinates), to be edited beside
    /// the page.
    void markdownBoxRequested(int page, double x, double y);
    /// A PDF link was tapped (the UI offers to follow it).
    void linkTapped(const QString& uri, int page, QRectF viewRect);
    void navigationChanged();
    /// currentPageNo() changed (the primary view: the session's current page).
    void currentPageChanged(qulonglong page);
    /// PDF text was selected (Select mode): the UI offers marking / copying it; rect in screen coordinates.
    void pdfTextSelected(QRectF viewRect);
    void pdfTextSelectionCleared();
    /// The setsquare / compass changed on its own (e.g. put aside because its page went).
    void geometryChanged();
    /// The curtain came or went, or its handles did.
    void curtainChanged();
    /// Something went wrong that the user should know (e.g. a pasted picture could not be saved).
    void messageRequested(const QString& title, const QString& text);
    /// The "Load image" of a web picture in a Markdown text was tapped (qt/docs/features/md-images.md): the UI shows
    /// the address and fetches it when the user agrees.
    void imageLoadRequested(const QString& url);
    /// A snip's picture was drawn (null: nothing to copy): of the page (0-based), the area (page points); `capped`:
    /// with fewer pixels than the resolution asked for (the size limit)
    void snipped(const QImage& image, int page, const QRectF& area, bool capped);
    /// "Copy handwriting as text" swept over a page (0-based): the path, page points (one point: a tap)
    void inkSwept(int page, const QPolygonF& path);
    /// A pasted snip came with a link to its source page (offerSnipLink): the UI offers to add it
    void snipLinkOffered(const QString& title);

private:
    /// A snip is being drawn
    bool snipBusy() const;
    void rebuildPages();
    /// Drop the queued renders of all pages and wait for the running ones (the pages go)
    void cancelRenders();
    void refreshLayout();
    DocumentLayout::Config layoutConfig() const;
    /// Lay out again after the layout settings changed, keeping the current page in view
    void relayout();
    /// Snapping to pages (the setting, or presenting)
    void applyScrolling();
    bool presenting = false;
    /// The audience's view that shows this one's strokes, laser pointer and curtain, and the other way round
    CanvasView* mirrorTo = nullptr;
    CanvasView* mirrorOf = nullptr;
    std::vector<QMetaObject::Connection> mirrorConnections;
    /// The audience's curtain takes the place of this view's
    void curtainToMirror();
    /// The zoom before presenting (the fit that was kept, else the zoom itself)
    double zoomBeforePresenting = 0;
    ViewController::Fit fitBeforePresenting = ViewController::Fit::None;
    void updateVisibility();
    /// The page the view was sent to: the current one while it can be seen, until the view is scrolled or zoomed
    std::optional<size_t> jumpedPage;
    /// A scroll or zoom change: the visibility update (the current page, the models, the sidebar that follows) at
    /// most every few milliseconds - the mouse sends more moves than there are frames.
    void viewChanged();
    void updateRenderParams();
    /// What a buffer of the page at the current zoom takes (bytes), or what its buffer takes if that is more
    qint64 pageBytes(size_t index) const;

    DocumentSession& session;
    RenderService& renderService;
    DocumentLayout layout;
    ZoomControl zoomControl;  ///< upstream's zoom values for reused tools (from the view controller)
    ViewController viewController;
    /// The PDF cache of the pages in view. Shared: a render takes it (rasterPdfCache) and holds it while it draws, and
    /// a worker evicts its entries, so a replaced cache goes when the last of them is done with it. Replaced on the UI
    /// thread under pdfCacheMutex; other threads read it under the lock (the UI thread may read it without).
    std::shared_ptr<PdfCache> pdfCache;
    mutable std::mutex pdfCacheMutex;
    /// Evict the PDF cache but for these PDF pages, on a worker (it waits for a running PDF render)
    void evictPdfCache(std::unordered_set<size_t> keep);
    /// A replaced cache: emptied on a worker; it goes there, or with the last render that still holds it
    static void retirePdfCache(std::shared_ptr<PdfCache> cache);
    /// For pages rendered in advance: an instance of the PDF of their own (loaded on first use, by a worker; shared
    /// like `pdfCache`, under backgroundPdfMutex)
    mutable std::mutex backgroundPdfMutex;
    mutable std::shared_ptr<PdfCache> backgroundPdfCache;
    mutable bool backgroundPdfLoaded = false;
    /// The background cache (loaded on first use; nullptr: the PDF cannot be loaded again, the renders use `pdfCache`)
    std::shared_ptr<PdfCache> backgroundCache() const;
    size_t pdfCachePages = 0;  ///< the pages of the PDF of `pdfCache`
    std::vector<std::unique_ptr<CanvasPage>> pages;
    bool shown = false;
    bool readingOnly = false;
    bool sourceLinked = false;
    double edgeTapWidth = 0;
    bool replaying = false;
    std::shared_ptr<TimelineReplay> replayState;  ///< (render threads ask it for the filter, under replayMutex)
    mutable std::mutex replayMutex;
    /// Every page with a picture is drawn again (the replay came or went)
    void rerenderDrawnPages();
    bool rotatable = true;
    bool snapVertically = false;
    std::pair<size_t, size_t> window{1, 0};
    /// The last plan trimmed this view (it was not the current one): it has no window of its own
    bool trimmed = false;
    int visibilityDelay = 8;
    Clock* clock = &Clock::steady();
    std::optional<double> lastVisibilityMs;  ///< when the visibility was last updated (clock)
    ClockTimer visibilityTimer;
    std::optional<PlaceMark> shownMark;  ///< markPlace
    ClockTimer markTimer;
    quint64 markCount = 0;
    int markWaits = 0;  ///< how often the mark's time began anew (its page was not drawn yet)
    /// Visibility updates so far (tests)
    quint64 visibilityCount = 0;
    std::function<QImage(size_t)> standInSource;
    LinkSource linkSource;
    /// XQT_PERF: pages in view waiting for their render at the current zoom, since when (ms since the epoch)
    std::unordered_map<const CanvasPage*, qint64> sharpWanted;
    double dpr = 1.0;
    /// The screen the view is shown on (none yet: 100 % stays at 96 dpi)
    ScreenCalibration::Display shownOn;
    bool hasDisplay = false;
    /// 100 % from the calibration of the screen the view is on
    void applyZoom100();
    /// The zoom and the device pixel ratio the renders use (rasterParams), set together on the UI thread
    /// (updateRenderParams) and read together by the render threads: a render never pairs a new zoom with an old ratio.
    RasterParams renderParams;
    mutable std::mutex renderParamsMutex;
    std::unique_ptr<EditSelection> selection;
    /// The links of a page (CanvasPage::linkSpots): looked for in the document
    std::vector<LinkSpot> findLinkSpots(size_t index) const;
    int linkSearches = 0;
    std::unique_ptr<TextEditor> textEditor;
    std::unique_ptr<MarkdownEditor> markdownEditor;
    EmojiCompletion completion;
    QVariantMap signature;
    size_t signatureOf = 0;  ///< the text, the cursor and the place on the screen it was worked out for
    QElapsedTimer signatureLooked;
    struct MarkdownSelection {
        const EditSelection* selection = nullptr;
        /// The pages whose selected layer is their Markdown layer for now, with the layer selected before, and
        /// whether the Markdown layer was made for this (made for nothing: removed again).
        struct Page {
            PageRef page;
            Layer::Index before = 0;
            Layer* created = nullptr;
        };
        std::vector<Page> pages;
        /// A selection in sticky notes (not of Markdown texts): the notes that are their pages' selected layers
        std::vector<const Layer*> notes;
        bool inNotes = false;
    };
    std::optional<MarkdownSelection> markdownSelection;
    /// Where things pasted or inserted go: the selected sticky note (`selected`), or the one that can be written on at a
    /// point of a page (nothing: the page takes them)
    struct NoteTarget {
        Layer* note = nullptr;
        size_t page = 0;
        sticky::Look look;
        bool selected = false;
    };
    std::optional<NoteTarget> noteTarget(size_t page, std::optional<QPointF> pagePoint) const;
    std::function<std::optional<QPointF>()> mousePointer;
    CursorSelectionType selectionDrag{};
    QPointF selectionDragFrom;
    const XojPageView* selectionDragPage = nullptr;
    void endMarkdownSelection();
    double markdownTextSize = 10;    ///< of this font size
    bool markdownInPanel = false;    ///< Markdown text boxes are edited beside the page (tests; normally on the page)
    PluginPreview preview;
    GeometryToolLayer geometry{*this};
    CurtainLayer curtainLayer{*this};
    std::unique_ptr<StickyNotes> stickyNotes;

    // Comments (CanvasComments.cpp)
    std::vector<Stroke*> markSelectedText(PdfTextMode mode);
    bool commentsAllowed() const;
    std::optional<std::pair<size_t, QPointF>> pagePointAt(QPointF viewPos) const;
    bool newComment(size_t page, const std::vector<Stroke*>& mark, bool own, UndoGathering* gathering = nullptr);
    void commentWritingStarts(size_t page, double x, double y, md::Style& style);
    void commentWritingEnds();
    void dropEmptyComment();
    std::optional<std::pair<size_t, QPointF>> offeredMark;  ///< markAt's: the page and the place on it
    /// The card being written on (or new and still empty)
    struct WrittenComment {
        PageRef page;
        Layer* card = nullptr;
        double height = 0;   ///< before the writing
        bool fresh = false;  ///< just made
        std::string step;    ///< what undo said right after it was made
    };
    std::optional<WrittenComment> writtenComment;
    /// The card of a collection whose quote is being written (session/CollectedCard.h)
    struct WrittenCard {
        PageRef page;
        Layer* card = nullptr;
        double height = 0;   ///< before the writing
        bool tight = false;  ///< it was no higher than its content
    };
    std::optional<WrittenCard> writtenCard;
    void cardWritingEnds(MarkdownEditor& editor);
    bool pressOnComment = false;  ///< the press going on is on that card (the pen may write on it)

    std::unique_ptr<PdfPictures> pictures;  ///< pdfPictures()
    std::unique_ptr<MixedSelection> mixedSelection;
    std::unique_ptr<MarkdownBoxResize> boxResizer;
    std::unique_ptr<PdfElemSelection> pdfSelection;
    CanvasPage* pdfSelectionPage = nullptr;
    std::unique_ptr<DrawnTextSelection> textSelection;  ///< the same in a text file for reading only
    QPointF textSelectionFrom;                          ///< where a drag of the PDF text tool began in it (view)
    /// Tells of the selected text of a text file (finishPdfSelection's part for it); returns `selected`.
    bool tellTextSelection(bool selected);
    PdfTextMode pdfTextMode = PdfTextMode::Highlight;
    std::optional<Color> pdfHighlightColor;
    /// A place in the document: a page (kept even if it is moved) and the view's top-left on it (points).
    struct NavPoint {
        PageRef page;
        QPointF offset;
    };
    NavPoint currentPlace() const;
    /// Before a jump to `page`: where the view is goes onto the back stack (not for a jump within that page).
    void rememberPlaceBefore(size_t page);
    bool restorePlace(const NavPoint& place);
    /// Remember the place before a jump (Back comes back to it)
    void pushPlace(const NavPoint& here);
    std::vector<NavPoint> backStack, forwardStack;
    /// A second view's current page (the primary view's is the session's)
    size_t ownPage = 0;
    /// The DocumentListener's page selection (and the second view's own): the pen leaves a sticky note's layer, and a
    /// selection of Markdown texts moved there
    void markdownSelectionOnPage(size_t page);
    quint64 selectionRev = 0;
    bool selectMore = false;
    ToolType selectMoreTool = TOOL_NONE;  ///< the tool it was switched on with (another tool ends it)
    /// The snip being drawn (waited for when the view goes)
    std::future<void> snipJob;
    /// The sticker being written (waited for when the view goes)
    std::future<void> stickerJob;
    /// The lasso the last selection was made with, on its page (stickerSource)
    PageRef lassoPage;
    std::vector<xoj::util::Point<double>> lasso;
    /// The link offered for a pasted snip (offerSnipLink)
    struct SnipLink {
        QString title;
        QString link;
        const Image* image = nullptr;  ///< (only compared, never read: it may be gone)
        PageRef page;
        std::string markdown;
    };
    std::optional<SnipLink> snipLink;
    /// A link marker (pasteLinkMarker): its text, on the page at that point (points)
    bool addLinkMarker(const QString& text, size_t page, QPointF onPage);
};

}  // namespace xqt
