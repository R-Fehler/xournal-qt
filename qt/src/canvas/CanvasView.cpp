#include "CanvasView.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <shared_mutex>
#include <limits>
#include <QMimeData>
#include <pango/pango.h>
#include <QGuiApplication>
#include <QClipboard>
#include <QBuffer>
#include <QDateTime>
#include <QThreadPool>

#include "PagePictures.h"
#include "control/PdfCache.h"
#include "model/LineStyle.h"
#include "model/Point.h"
#include "undo/GroupUndoAction.h"
#include "view/overlays/PdfElementSelectionView.h"
#include "control/tools/PdfElemSelection.h"
#include "model/LinkDestination.h"
#include "pdf/base/XojPdfAction.h"
#include "view/overlays/OverlayView.h"
#include "config.h"
#include "util/serializing/InputStreamException.h"
#include "util/serializing/ObjectOutputStream.h"
#include "util/serializing/ObjectInputStream.h"
#include "util/serializing/BinObjectEncoding.h"
#include "undo/AddUndoAction.h"
#include "undo/InsertUndoAction.h"
#include "model/XojPage.h"
#include "model/Layer.h"
#include "model/Link.h"
#include "model/TexImage.h"
#include "model/Image.h"
#include "model/Text.h"
#include "gui/XournalppCursor.h"
#include "undo/TextBoxUndoAction.h"
#include "undo/UndoRedoHandler.h"
#include "undo/DeleteUndoAction.h"
#include "model/Stroke.h"
#include "control/Tool.h"
#include "control/ToolHandler.h"
#include "control/layer/LayerController.h"
#include "control/tools/CursorSelectionType.h"
#include "control/tools/EditSelection.h"
#include "control/settings/Settings.h"
#include "util/TextLinks.h"
#include "model/Document.h"
#include "model/MarkdownText.h"
#include "model/DocumentChangeType.h"
#include "render/RegionImage.h"
#include "render/RenderService.h"

#include "pdf/base/XojPdfDocument.h"

#include "CanvasMemory.h"
#include "CanvasPage.h"
#include "DrawnTextSelection.h"
#include "MarkdownBoxResize.h"
#include "MarkdownEditor.h"
#include "MarkdownFile.h"
#include "MdBox.h"
#include "TodoStamp.h"
#include "session/PageMargins.h"
#include "session/TextDocument.h"
#include "PageNoteSpace.h"
#include "Perf.h"
#include "Snip.h"
#include "StickyNotes.h"
#include "TextEditor.h"
#include "TimelineReplay.h"
#include "session/AppContext.h"
#include "session/DocumentSearch.h"
#include "session/DocumentLink.h"
#include "session/DocumentSession.h"
#include "session/ElementData.h"
#include "session/ElementTimes.h"
#include "session/InlineMarkdown.h"
#include "session/MarkdownLinks.h"
#include "session/Timeline.h"
#include "session/StickyNote.h"
#include "audio/DocumentAudio.h"
#include "session/PdfEncryption.h"

namespace xqt {

namespace {
/// Upstream's clipboard target for elements (ClipboardHandler).
constexpr auto XOURNAL_MIME = "application/xournal";
}  // namespace

CanvasView::CanvasView(DocumentSession& session, QObject* parent):
        QObject(parent),
        session(session),
        renderService(*session.getApp().getRenderService()),
        viewController(&layout) {
    stickyNotes = std::make_unique<StickyNotes>(*this);
    textSelection = std::make_unique<DrawnTextSelection>(*this);
    mixedSelection = std::make_unique<MixedSelection>(*this);
    boxResizer = std::make_unique<MarkdownBoxResize>(*this);
    pdfCache = std::make_shared<PdfCache>(session.getDocument()->getPdfDocument(), session.getSettings());
    // (the rendered pages are kept by CanvasMemory: the PDF cache only serves edits of the visible ones)
    pdfCache->setMaxSize(std::min<size_t>(4, static_cast<size_t>(std::max(1, session.getSettings()->getPdfPageCacheSize()))));
    pdfCachePages = session.getDocument()->getPdfPageCount();
    registerListener(&session);
    session.addView(this, &zoomControl);  // (the first one is the primary view)
    ownPage = std::min(session.getCurrentPageNo(), session.getDocument()->getPageCount());
    rebuildPages();
    // (a tap or a drag moves the cursor of the text being written: the emoji suggestions follow)
    connect(this, &CanvasView::updateRequested, this, &CanvasView::refreshEmojiCompletion);
    // (and every change of the Markdown being written, also one that only moves the cursor or selects: the
    // formatting bar's edits, MarkdownEditor::applyEdit, do not come as keys)
    connect(this, &CanvasView::markdownCursorChanged, this, &CanvasView::refreshEmojiCompletion);

    connect(&viewController, &ViewController::zoomChanged, this, [this] {
        // Like upstream: while zooming, show the existing buffers scaled and render sharp only once the zoom is stable.
        renderService.blockRerenderZoom();
        updateRenderParams();
        zoomControl.setZoom(viewController.zoom(), viewController.zoom100());
    });
    connect(&viewController, &ViewController::zoom100Changed, this,
            [this] { zoomControl.setZoom(viewController.zoom(), viewController.zoom100()); });
    connect(&viewController, &ViewController::zoomSettled, this, [this] {
        renderService.unblockRerenderZoom();  // (a pinch ended: no need to wait longer)
        updateVisibility();
    });
    connect(&viewController, &ViewController::changed, this, [this] {
        Perf::add(Perf::Scrolls);
        viewChanged();
        Q_EMIT updateRequested();
    });
    markTimer.setSingleShot(true);
    connect(&markTimer, &ClockTimer::timeout, this, [this] {
        size_t at = npos;
        for (size_t i = 0; shownMark && i < pages.size(); ++i) {
            if (pages[i]->getPage() == shownMark->page) {
                at = i;
            }
        }
        // (a document just opened: the page may take longer to draw than the mark is shown)
        if (at != npos && !pages[at]->bufferInfo().valid && ++markWaits < 5) {
            markTimer.start(PLACE_MARK_MS);
            return;
        }
        shownMark.reset();
        Q_EMIT updateRequested();
    });
    visibilityTimer.setSingleShot(true);
    connect(&visibilityTimer, &ClockTimer::timeout, this, [this] {
        lastVisibilityMs = clock->nowMs();
        updateVisibility();
    });
    // (the primary view only: a second view of the document stays where its reader is)
    connect(&session, &DocumentSession::scrollToPageRequested, this, [this](qulonglong page) {
        if (isPrimary()) {
            viewController.scrollToPage(page);
        }
    });
    connect(&session, &DocumentSession::scrollToRectRequested, this, [this](qulonglong page, QRectF rect) {
        if (isPrimary()) {
            viewController.scrollToPageRect(page, rect);
        }
    });
    connect(&session, &DocumentSession::currentPageChanged, this, [this](qulonglong page) {
        if (isPrimary()) {
            Q_EMIT currentPageChanged(page);
        }
    });
    // The curtain goes along to the page the view is at
    connect(this, &CanvasView::currentPageChanged, this, [this] { curtainLayer.currentPageChanged(); });
    // Search hits are drawn by the canvas item over the pages.
    connect(&session.search(), &DocumentSearch::changed, this, &CanvasView::updateRequested);
    // Upstream's Control::clearSelectionEndText (before saving, undo, page operations, ...): the elements go back.
    connect(&session, &DocumentSession::clearSelectionRequested, this, [this] {
        endTextEditing();
        clearPdfTextSelection();
        if (selection || mixedSelection->active()) {
            clearSelection();
        }
    });
    // (an undo or a change elsewhere may take away what several notes selected together hold)
    connect(&session, &DocumentSession::undoRedoStateChanged, this, [this] { mixedSelection->validate(); });
    // Another tool ends the text editing (upstream: ToolHandler listener).
    connect(&session.getApp(), &AppContext::activeToolChanged, this, [this] {
        if ((textEditor || markdownEditor) && this->session.getToolHandler()->getToolType() != TOOL_TEXT &&
            !textMode()) {  // (a text file is written whatever the tool)
            endTextEditing();
        }
        // A sticky note stays selected for the select tools; the pen (or any other tool) writes on it
        if (stickyNotes->hasSelection() && !stickyNotes->dragging() &&
            !isSelectToolType(this->session.getToolHandler()->getToolType())) {
            stickyNotes->clearSelection();
        }
        if (mixedSelection->active() && !mixedSelection->dragging() &&
            !isSelectToolType(this->session.getToolHandler()->getToolType())) {
            clearSelection();  // (several notes selected: the same)
        }
        if (selectMore && this->session.getToolHandler()->getToolType() != selectMoreTool) {
            setSelectingMore(false);  // (another tool: select more ends; the selection stays as it may)
        }
    });
    // Select more ends with the selection (checked once whatever changed it is done: toggling takes the selection
    // apart and makes it again)
    const auto checkSelectMore = [this] {
        if (selectMore) {
            QMetaObject::invokeMethod(
                    this, [this] { setSelectingMore(selectMore && canSelectMore()); }, Qt::QueuedConnection);
        }
    };
    connect(this, &CanvasView::selectionChanged, this, checkSelectMore);
    connect(this, &CanvasView::noteSelectionChanged, this, checkSelectMore);
    // Column layout changed in the settings: lay out again, keep the current page in view.
    connect(&session.getApp(), &AppContext::settingsChanged, this, [this] {
        applyZoom100();  // (a screen was calibrated)
        viewController.setSmallestZoom(smallestZoomSetting(*this->session.getSettings()) / 100.0);
        applyScrolling();
        if (layoutConfig() != layout.getConfig()) {
            relayout();
        }
    });
    applyScrolling();
    viewController.setSmallestZoom(smallestZoomSetting(*session.getSettings()) / 100.0);

    updateRenderParams();
    CanvasMemory::instance().add(this);
}

PdfPictures& CanvasView::pdfPictures() {
    if (!pictures) {
        pictures = std::make_unique<PdfPictures>();
        connect(pictures.get(), &PdfPictures::known, this, &CanvasView::updateRequested);
    }
    return *pictures;
}

CanvasView::~CanvasView() {
    setMirror(nullptr);
    if (mirrorOf) {
        mirrorOf->setMirror(nullptr);  // (the audience's view goes first)
    }
    if (snipJob.valid()) {
        snipJob.wait();  // (it draws a page of this document)
    }
    if (stickerJob.valid()) {
        stickerJob.wait();  // (it draws a page of this document)
    }
    cancelRenders();  // (first: the workers start nothing of this view while it is taken down)
    CanvasMemory::instance().remove(this);
    geometry.hide();  // before its page goes
    curtainLayer.hide();
    endTextEditing();
    pdfSelection.reset();
    textSelection->clear();
    selection.reset();  // the selected elements go back into the document
    if (markdownSelection) {
        for (const Layer* note: markdownSelection->notes) {
            sticky::holdLayer(note, false);  // (a selection in a sticky note: the note is let go)
        }
    }
    session.removeView(this);
    unregisterListener();
    pages.clear();  // detaches and cancels the rasters
}

std::optional<size_t> CanvasView::indexOf(const CanvasPage* page) const {
    for (size_t i = 0; i < pages.size(); ++i) {
        if (pages[i].get() == page) {
            return i;
        }
    }
    return std::nullopt;
}

QRectF CanvasView::pageViewRect(size_t index) const {
    const double zoom = viewController.zoom();
    const QRectF r = layout.pageRect(index, zoom);
    return r.translated(viewController.contentOrigin());
}

CanvasPage* CanvasView::pageAt(QPointF viewPos) const {
    if (auto idx = layout.pageAt(viewController.viewToContent(viewPos), viewController.zoom())) {
        return pages[*idx].get();
    }
    return nullptr;
}

std::pair<size_t, size_t> CanvasView::visiblePages() const {
    return layout.pagesIn(viewController.visibleContentRect(), viewController.zoom());
}

void CanvasView::setDevicePixelRatio(double value) {
    if (value <= 0 || value == dpr) {
        return;
    }
    dpr = value;
    updateRenderParams();
    for (auto& p: pages) {
        if (p->getRaster().withBuffer([](xoj::view::Mask& m) { return m.isInitialized(); })) {
            p->rerenderPage();
        }
    }
}

void CanvasView::setDisplay(const ScreenCalibration::Display& display) {
    shownOn = display;
    hasDisplay = true;
    applyZoom100();
}

void CanvasView::applyZoom100() {
    if (hasDisplay) {
        viewController.setZoom100(ScreenCalibration::zoom100(*session.getSettings(), shownOn));
    }
}

void CanvasView::updateRenderParams() {
    std::lock_guard lock(renderParamsMutex);
    renderParams = RasterParams{viewController.zoom(), dpr};
}

CanvasPage* CanvasView::canvasPageOf(const XojPage* page) const {
    for (const auto& p: pages) {
        if (p->getPage().get() == page) {
            return p.get();
        }
    }
    return nullptr;
}

size_t CanvasView::nearestPage(QPointF viewPos) const {
    const size_t page = layout.nearestPage(viewController.viewToContent(viewPos), viewController.zoom());
    return pages.empty() ? 0 : std::min(page, pages.size() - 1);
}

void CanvasView::cancelRenders() {
    std::unordered_set<const PageRaster*> rasters;
    for (const auto& p: pages) {
        rasters.insert(&p->getRaster());
    }
    renderService.cancel(rasters);
}

void CanvasView::rebuildPages() {
    textFileChanged();
    stickyNotes->pageGoing(stickyNotes->selectedPage());
    mixedSelection->pageGoing(mixedSelection->selectedPage());
    boxResizer->pagesGoing();
    geometry.allPagesGoing();
    curtainLayer.allPagesGoing();
    sharpWanted.clear();
    cancelRenders();
    pages.clear();
    Document* doc = session.getDocument();
    size_t n = 0;
    {
        std::shared_lock lock(*doc);
        n = doc->getPageCount();
    }
    pages.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        pages.push_back(std::make_unique<CanvasPage>(*this, doc->getPage(i)));
        // Xournal++ selects each page's top layer, which may be a sticky note: the page's own layer instead
        sticky::leaveNoteLayer(*doc, pages.back()->getPage());
    }
    refreshLayout();
    geometry.pagesChanged();
    curtainLayer.pagesChanged();
}

DocumentLayout::Config CanvasView::layoutConfig() const {
    DocumentLayout::Config c;
    if (presenting) {
        // One page after the other, each filling the screen
        c.horizontal = true;
        c.noMargins = true;
        return c;
    }
    // Upstream's view settings (viewColumns, showPairedPages, numPairsOffset; sideways: viewFixedRows, viewRows).
    const Settings* s = session.getSettings();
    c.columns = static_cast<size_t>(std::max(1, s->getViewColumns()));
    c.paired = s->isShowPairedPages();
    c.pairsOffset = static_cast<size_t>(std::max(0, s->getPairsOffset()));
    c.horizontal = s->isViewFixedRows();
    c.rows = static_cast<size_t>(std::max(1, s->getViewRows()));
    return c;
}

bool CanvasView::snapSetting(Settings& settings) {
    // Off until chosen (View → Stop on whole pages); presenting always stops on whole pages (applyScrolling). (The
    // author, 2026-12-17: "per default i want 'stop on whole pages' to be disabled in readonly mode. that should be a
    // concious choice. it only makes sense for presenter mode to be active per default.")
    bool snap = false;
    settings.getCustomElement("xournalQt").getBool("snapPages", snap);
    return snap;
}

bool CanvasView::rotateGestureSetting(Settings& settings) {
    bool on = true;
    settings.getCustomElement("xournalQt").getBool("rotateGesture", on);
    return on;
}

int CanvasView::smallestZoomSetting(Settings& settings) {
    int percent = ViewController::SMALLEST_ZOOM_DEFAULT;
    settings.getCustomElement("xournalQt").getInt("smallestZoom", percent);
    return std::clamp(percent, ViewController::SMALLEST_ZOOM_MIN, ViewController::SMALLEST_ZOOM_MAX);
}

bool CanvasView::rotationGestureAllowed() const {
    return rotateGestureSetting(*session.getSettings()) && rotationAllowed();
}

void CanvasView::applyScrolling() {
    viewController.setSnapping(presenting || snapSetting(*session.getSettings()), presenting ? 1 : 0);
    viewController.setSnappingVertically(snapVertically && !presenting);
    viewController.setPresenting(presenting);  // (zoomed in on a slide: the view stays on it)
}

void CanvasView::setSnapVertically(bool on) {
    snapVertically = on;
    applyScrolling();
}

void CanvasView::setPresenting(bool on) {
    if (on == presenting) {
        return;
    }
    const size_t page = currentPageNo();
    if (on) {
        viewController.setRotation(0);  // (presenting shows the pages upright)
        zoomBeforePresenting = viewController.zoom();
        fitBeforePresenting = viewController.keptFit();
    }
    presenting = on;
    applyScrolling();
    refreshLayout();
    if (on) {
        viewController.fitPresentedPage(page);
        return;
    }
    if (fitBeforePresenting != ViewController::Fit::None || zoomBeforePresenting <= 0) {
        viewController.fitDefault(page);
    } else {
        const QSizeF size = viewController.viewSize();
        viewController.setZoom(zoomBeforePresenting, QPointF(size.width() / 2, size.height() / 2));
    }
    viewController.scrollToPage(page);
}

// --- the audience's screen of the presenter view ----------------------------------------------------------------

void CanvasView::setMirror(CanvasView* audience) {
    if (audience == mirrorTo || audience == this || (audience && &audience->session != &session)) {
        return;
    }
    for (const auto& c: std::exchange(mirrorConnections, {})) {
        disconnect(c);
    }
    if (mirrorTo) {
        mirrorTo->mirrorOf = nullptr;
        for (const auto& p: mirrorTo->pages) {
            p->dropMirroredViews();
        }
        mirrorTo->curtainLayer.hide();
    }
    mirrorTo = audience;
    if (!audience) {
        return;
    }
    if (audience->mirrorOf) {
        audience->mirrorOf->setMirror(nullptr);
    }
    audience->mirrorOf = this;
    // (the curtain moves without telling more than a repaint: whatever is drawn again, the audience's follows)
    mirrorConnections.push_back(connect(this, &CanvasView::updateRequested, this, &CanvasView::curtainToMirror));
    mirrorConnections.push_back(connect(this, &CanvasView::curtainChanged, this, &CanvasView::curtainToMirror));
    mirrorConnections.push_back(connect(audience, &CanvasView::currentPageChanged, this, &CanvasView::curtainToMirror));
    curtainToMirror();
}

void CanvasView::curtainToMirror() {
    if (mirrorTo) {
        mirrorTo->curtainLayer.follow(curtainLayer);
    }
}

void CanvasView::relayout() {
    const size_t page = currentPageNo();
    refreshLayout();
    if (presenting) {
        viewController.fitPresentedPage(page);
        return;
    }
    if (viewController.keptFit() == ViewController::Fit::Rect) {
        viewController.layoutChanged();  // (the audience's screen of the presenter view keeps its slide)
        return;
    }
    viewController.fitDefault(page);
    viewController.scrollToPage(page);
}

// --- selection (port of upstream XournalView) ------------------------------------------------------------------

void CanvasView::clearSelection() {
    mixedSelection->clear();
    stickyNotes->clearSelection();
    // xournal-qt: groups that come into a layer where another group has their number get new ones (moved to another
    // page or into a note; qt/docs/features/groups.md)
    if (selection && selection->getSourceLayer()) {
        std::vector<Element*> elements;
        for (const Element* e: selection->getElementsView()) {
            elements.push_back(const_cast<Element*>(e));  // (the selection's own)
        }
        std::shared_lock lock(*session.getDocument());
        groups::separate(elements, *selection->getSourceLayer(), *session.getDocument());
    }
    // Deleting the EditSelection puts the elements back into their layer.
    const bool ofMarkdown = selection && markdownSelection && markdownSelection->selection == selection.get();
    selection.reset();
    if (ofMarkdown) {
        endMarkdownSelection();
    }
    session.getCursor()->setMouseSelectionType(CURSOR_SELECTION_NONE);
    session.getToolHandler()->setSelectionEditTools(false, false, false, false);
    ++selectionRev;
    Q_EMIT selectionChanged(false);
    Q_EMIT updateRequested();
}

void CanvasView::deleteSelection(EditSelection* sel) {
    if (sel == nullptr) {
        sel = selection.get();
        if (!sel && mixedSelection->active()) {
            mixedSelection->deleteAll();  // (several notes, with elements: one step)
            return;
        }
        if (!sel && stickyNotes->hasSelection()) {
            stickyNotes->deleteSelected();  // (the selection is a sticky note)
            return;
        }
    }
    if (sel) {
        auto undo = std::make_unique<DeleteUndoAction>(sel->getSourcePage(), false);
        sel->fillUndoItem(undo.get());
        session.getUndoRedoHandler()->addUndoAction(std::move(undo));
        clearSelection();
        repaintSelection(true);
    }
}

void CanvasView::setSelection(EditSelection* sel) {
    clearSelection();
    selection.reset(sel);
    bool canChangeSize = false, canChangeColor = false, canChangeFill = false, canChangeLineStyle = false;
    for (const Element* e: selection->getElementsView()) {
        if (e->getType() == ELEMENT_TEXT) {
            canChangeColor = true;
        } else if (e->getType() == ELEMENT_STROKE) {
            canChangeSize = true;
            const auto* s = dynamic_cast<const Stroke*>(e);
            if (s->getToolType() == StrokeTool::PEN) {
                canChangeColor = canChangeFill = canChangeLineStyle = true;
                break;
            }
            if (s->getToolType() == StrokeTool::HIGHLIGHTER) {
                canChangeColor = canChangeFill = true;
            }
        }
    }
    session.getToolHandler()->setSelectionEditTools(canChangeColor, canChangeSize, canChangeFill, canChangeLineStyle);
    Q_EMIT selectionChanged(true);
    repaintSelection();
}

void CanvasView::repaintSelection(bool) {
    ++selectionRev;
    Q_EMIT updateRequested();
}

bool CanvasView::copySelection() {
    // Port of ClipboardHandler::copy (the Xournal part and the text part)
    if (!selection && mixedSelection->active()) {
        return mixedSelection->copy();  // (several notes, with elements: all of it, in its layout)
    }
    if (!selection) {
        return stickyNotes->copySelected();  // (a selected sticky note: the whole note; nothing selected: nothing)
    }
    ObjectOutputStream out(new BinObjectEncoding());
    out.writeString(PROJECT_STRING);
    selection->serialize(out);
    GString* data = out.stealData();
    auto* mime = new QMimeData;
    mime->setData(XOURNAL_MIME, QByteArray(data->str, static_cast<qsizetype>(data->len)));
    g_string_free(data, TRUE);
    // xournal-qt: the groups beside it (qt/docs/features/groups.md), only when there are any
    std::vector<const Element*> copied;
    for (const Element* e: selection->getElementsView()) {
        copied.push_back(e);
    }
    if (groups::stateOf(copied).canUngroup) {
        mime->setData(groups::CLIPBOARD_MIME, QByteArray::fromStdString(groups::clipboardNumbers(copied)));
    }
    // xournal-qt: the plugins' data on the elements (a copied plot is a plot again where it is pasted: ElementData.h)
    if (const std::string data = elementdata::clipboardData(copied); !data.empty()) {
        mime->setData(elementdata::CLIPBOARD_MIME, QByteArray::fromStdString(data));
    }
    // xournal-qt: which texts are Markdown outside the Markdown layer (a plot's labels, InlineMarkdown.h), for a
    // version that pastes no data
    if (std::any_of(copied.begin(), copied.end(), [](const Element* e) {
            return e->getType() == ELEMENT_TEXT && md::isInlineMarkdown(*static_cast<const Text*>(e));
        })) {
        QByteArray marks;
        for (const Element* e: copied) {
            marks += e->getType() == ELEMENT_TEXT && md::isInlineMarkdown(*static_cast<const Text*>(e)) ? "1" : "0";
        }
        mime->setData(md::INLINE_CLIPBOARD_MIME, marks);
    }
    QString text;
    for (const Element* e: selection->getElementsView()) {
        if (e->getType() == ELEMENT_TEXT) {
            text += (text.isEmpty() ? "" : "\n") + QString::fromStdString(static_cast<const Text*>(e)->getText());
        }
    }
    if (!text.isEmpty()) {
        mime->setText(text);
        links::setHolder(*mime, session.documentFile());  // (for the links in it: MarkdownLinks.h)
    }
    QGuiApplication::clipboard()->setMimeData(mime);
    return true;
}

bool CanvasView::cutSelection() {
    if (!selection && mixedSelection->active()) {
        return mixedSelection->cut();
    }
    if (!selection && stickyNotes->hasSelection()) {
        return stickyNotes->cutSelected();
    }
    if (!copySelection()) {
        return false;
    }
    deleteSelection();
    return true;
}

// Text from the clipboard: a text element where the user pasted it (or in the middle of the page)
bool CanvasView::pasteText(const QString& content, std::optional<QPointF> viewPos) {
    size_t pNr = viewPos ? layout.pageAt(viewController.viewToContent(*viewPos), viewController.zoom())
                                   .value_or(currentPageNo())
                         : currentPageNo();
    const auto pointOn = [&](size_t index) {
        const double zoom = viewController.zoom();
        const QRectF pageRect = layout.pageRect(index, zoom);
        if (viewPos) {
            return (viewController.viewToContent(*viewPos) - pageRect.topLeft()) / zoom;
        }
        const QRectF visible = pageRect.intersected(viewController.visibleContentRect());
        return ((visible.isEmpty() ? pageRect : visible).center() - pageRect.topLeft()) / zoom;
    };
    QPointF onPage = pointOn(pNr);
    // Into a sticky note: the selected one (at its left, half way down), or the one there
    // (qt/docs/features/sticky-notes.md)
    const auto note = noteTarget(pNr, onPage);
    if (note) {
        pNr = note->page;
        if (note->selected) {
            onPage = QPointF(note->look.rect.x + sticky::TEXT_PADDING,
                             note->look.rect.y + note->look.rect.height / 2);
        }
    }
    const auto scope = actingScope(pNr);
    Document* doc = session.getDocument();
    PageRef page;
    Layer* layer = nullptr;
    {
        std::shared_lock lock(*doc);
        if (pNr >= doc->getPageCount()) {
            return false;
        }
        page = doc->getPage(pNr);
        layer = note ? note->note : page->getSelectedLayer();
    }
    if (!layer) {
        return false;
    }
    auto text = std::make_unique<Text>();
    text->setText(content.toStdString());
    text->setFont(session.getSettings()->getFont());
    // (the text tool's color, whatever tool is in hand: the lasso of "Copy as text", a highlighter, the hand)
    text->setColor(session.getToolHandler()->getTool(TOOL_TEXT).getColor());
    text->move(std::max(0.0, onPage.x()), std::max(0.0, onPage.y()));
    timeline::stampNew(*text);
    const Text* raw = text.get();
    doc->lock();
    layer->addElement(std::move(text));
    doc->unlock();
    session.getUndoRedoHandler()->addUndoAction(std::make_unique<InsertUndoAction>(page, layer, raw));
    page->firePageChanged();
    session.firePageChanged(pNr);
    Q_EMIT updateRequested();
    return true;
}

bool CanvasView::pasteLinkMarker(std::optional<QPointF> viewPos) {
    const auto copied = links::fromMime(QGuiApplication::clipboard()->mimeData());
    if (!copied) {
        return false;
    }
    Document* doc = session.getDocument();
    size_t pNr = currentPageNo();
    QPointF onPage(72, 72);
    PageRef page;
    if (const EditSelection* sel = getSelection()) {
        // Next to the selection: its top right
        page = sel->getSourcePage();
        const auto r = sel->getRect();
        onPage = QPointF(r.x + r.width + 4, r.y);
        std::shared_lock lock(*doc);
        const size_t idx = doc->indexOf(page);
        if (idx == npos) {
            return false;
        }
        pNr = idx;
    } else {
        if (viewPos) {
            pNr = layout.pageAt(viewController.viewToContent(*viewPos), viewController.zoom()).value_or(pNr);
        }
        const double zoom = viewController.zoom();
        const QRectF pageRect = layout.pageRect(pNr, zoom);
        if (viewPos) {
            onPage = (viewController.viewToContent(*viewPos) - pageRect.topLeft()) / zoom;
        } else {
            const QRectF visible = pageRect.intersected(viewController.visibleContentRect());
            onPage = ((visible.isEmpty() ? pageRect : visible).center() - pageRect.topLeft()) / zoom;
        }
        std::shared_lock lock(*doc);
        if (pNr >= doc->getPageCount()) {
            return false;
        }
    }
    return addLinkMarker(links::markerText(*copied, session.documentFile()), pNr, onPage);
}

bool CanvasView::addLinkMarker(const QString& markerText, size_t pNr, QPointF onPage) {
    Document* doc = session.getDocument();
    PageRef page;
    {
        std::shared_lock lock(*doc);
        if (pNr >= doc->getPageCount()) {
            return false;
        }
        page = doc->getPage(pNr);
    }
    // The page's Markdown layer (made if needed: at the bottom, the selected layer stays selected)
    Layer* layer = nullptr;
    {
        std::shared_lock lock(*doc);
        layer = md::markdownLayer(page);
    }
    if (!layer) {
        Layer::Index selected = 0;
        {
            std::shared_lock lock(*doc);
            selected = page->getSelectedLayerId();
        }
        layer = new Layer();
        layer->setName(std::string(xoj::markdown::LAYER_NAME));
        session.getLayerController()->insertLayer(page, layer, 0);  // (locks the document)
        std::unique_lock lock(*doc);
        page->setSelectedLayerId(selected > 0 ? selected + 1 : 0);
    }
    auto text = std::make_unique<Text>();
    text->setText(markerText.toStdString());
    const std::string family = session.getSettings()->getFont().getName();
    text->setFont(XojFont(family.empty() ? "Sans" : family, std::max(6.0, markdownTextSize * 0.85)));
    text->setColor(Color(0x1a, 0x5f, 0xd8));
    // As wide as its text (the box is what is selected and moved)
    text->setWrap(400);
    double width = 20;
    for (const md::Item& item: md::cachedLayout(text->getText(), md::styleOf(*text)).items) {
        if (item.kind == md::Item::Kind::Text && item.layout) {
            PangoRectangle logical;
            pango_layout_get_extents(item.layout.get(), nullptr, &logical);
            width = std::max(width, item.x + static_cast<double>(logical.x + logical.width) / PANGO_SCALE);
        }
    }
    text->setWrap(std::ceil(width) + 2);
    const double pageWidth = page->getWidth();
    const double pageHeight = page->getHeight();
    const double x = std::clamp(onPage.x(), 0.0, std::max(0.0, pageWidth - width - 2));
    const double y = std::clamp(onPage.y(), 0.0, std::max(0.0, pageHeight - 20));
    text->setTransformation(xoj::util::Matrix::TRANSLATION(x, y));
    timeline::stampNew(*text);
    const Text* raw = text.get();
    {
        std::unique_lock lock(*doc);
        layer->addElement(std::move(text));
    }
    session.getUndoRedoHandler()->addUndoAction(std::make_unique<InsertUndoAction>(page, layer, raw));
    page->firePageChanged();
    session.firePageChanged(pNr);
    Q_EMIT updateRequested();
    return true;
}

bool CanvasView::pasteElements(std::optional<QPointF> viewPos) {
    // Port of Control::clipboardPasteXournal
    const QMimeData* mime = QGuiApplication::clipboard()->mimeData();
    // The keys with the mouse resting on a sticky note: pasted into the note, where the mouse is
    if (!viewPos && mousePointer) {
        if (const auto at = mousePointer()) {
            if (const auto idx = layout.pageAt(viewController.viewToContent(*at), viewController.zoom())) {
                const QPointF onPage = (viewController.viewToContent(*at) -
                                        layout.pageRect(*idx, viewController.zoom()).topLeft()) /
                                       viewController.zoom();
                if (noteTarget(*idx, onPage) && !stickyNotes->hasSelection()) {
                    viewPos = at;
                }
            }
        }
    }
    // Several copied notes (with elements): the same, in their layout
    if (MixedSelection::clipboardHas()) {
        const size_t pNr = viewPos ? layout.pageAt(viewController.viewToContent(*viewPos), viewController.zoom())
                                             .value_or(currentPageNo())
                                   : currentPageNo();
        const auto scope = actingScope(pNr);
        return mixedSelection->paste(pNr);
    }
    // A copied sticky note: onto the page in view of this view (pasted at a place: the page there), where it was
    if (StickyNotes::clipboardHasNote()) {
        const size_t pNr = viewPos ? layout.pageAt(viewController.viewToContent(*viewPos), viewController.zoom())
                                             .value_or(currentPageNo())
                                   : currentPageNo();
        const auto scope = actingScope(pNr);
        return stickyNotes->paste(pNr);
    }
    // A copied link ("Copy link"): a link marker (qt/docs/features/links.md)
    if (mime && mime->hasFormat(links::MIME)) {
        return pasteLinkMarker(viewPos);
    }
    // Plain text from anywhere becomes a text element where it is pasted
    if (mime && !mime->hasFormat(XOURNAL_MIME) && !mime->hasImage() && mime->hasText() &&
        !mime->text().trimmed().isEmpty()) {
        return pasteText(mime->text(), viewPos);
    }
    // A snip (Snip.h): the picture at the size it had on its page; a link to that page is offered
    if (mime && mime->hasImage()) {
        if (const auto source = snip::decode(mime)) {
            QByteArray png = mime->data(QStringLiteral("image/png"));
            if (png.isEmpty()) {
                QBuffer buffer(&png);
                buffer.open(QIODevice::WriteOnly);
                qvariant_cast<QImage>(mime->imageData()).save(&buffer, "PNG");
            }
            const Image* image = nullptr;
            const std::optional<QSizeF> size =
                    source->area.isEmpty() ? std::nullopt : std::optional<QSizeF>(source->area.size());
            if (!insertImage(png, viewPos, size, &image)) {
                return false;
            }
            if (!source->link.isEmpty() && getSelection()) {
                offerSnipLink(source->title, source->link, image, getSelection()->getSourcePage());
            }
            return true;
        }
    }
    if (mime && !mime->hasFormat(XOURNAL_MIME) && mime->hasImage()) {
        // An image copied elsewhere (browser, screenshot tool): insert it as an image element.
        QByteArray png;
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        qvariant_cast<QImage>(mime->imageData()).save(&buffer, "PNG");
        return insertImage(png, viewPos);
    }
    if (!mime || !mime->hasFormat(XOURNAL_MIME)) {
        return false;
    }
    const QByteArray bytes = mime->data(XOURNAL_MIME);
    size_t pNr = currentPageNo();
    if (pNr >= pages.size()) {
        return false;
    }
    // Into a sticky note: the selected one, or the one at the paste point (qt/docs/features/sticky-notes.md)
    const auto pastePoint = [&](size_t index) {
        const double zoom = viewController.zoom();
        const QRectF pageRect = layout.pageRect(index, zoom);
        QRectF visible = pageRect.intersected(viewController.visibleContentRect());
        if (visible.isEmpty()) {
            visible = pageRect;
        }
        return viewPos ? (viewController.viewToContent(*viewPos) - pageRect.topLeft()) / zoom
                       : (visible.center() - pageRect.topLeft()) / zoom;
    };
    const auto note = noteTarget(pNr, pastePoint(pNr));
    if (note) {
        pNr = note->page;
    }
    const auto scope = actingScope(pNr);
    clearSelection();
    Document* doc = session.getDocument();
    doc->lock();
    PageRef page = doc->getPage(pNr);
    Layer* layer = note ? note->note : page->getSelectedLayer();
    doc->unlock();
    const Layer::Index before = note ? selectNoteLayer(page, layer) : 0;  // (dropped into the note)
    auto sel = std::make_unique<EditSelection>(&session, page, layer, pages[pNr].get());
    try {
        ObjectInputStream in;
        if (!in.read(bytes.constData(), static_cast<size_t>(bytes.size()))) {
            if (note) {
                restoreSelectedLayer(page, before);
            }
            return false;
        }
        const std::string version = in.readString();
        if (version != PROJECT_STRING) {
            g_message("Paste from %s to %s", version.c_str(), PROJECT_STRING);
        }
        sel->readSerialized(in);
        const int count = in.readInt();
        auto undo = std::make_unique<AddUndoAction>(page, false);
        // xournal-qt: their groups (qt/docs/features/groups.md), with new numbers on this page
        std::vector<groups::Id> pastedGroups;
        if (mime->hasFormat(groups::CLIPBOARD_MIME)) {
            pastedGroups = groups::fromClipboard(mime->data(groups::CLIPBOARD_MIME).toStdString(),
                                                 static_cast<size_t>(std::max(0, count)));
        }
        // xournal-qt: their data (ElementData.h); from an older version only whether texts are Markdown
        const std::vector<std::string> pastedData = elementdata::fromClipboard(
                mime->data(elementdata::CLIPBOARD_MIME).toStdString(), static_cast<size_t>(std::max(0, count)));
        const QByteArray inlineMarks = mime->data(md::INLINE_CLIPBOARD_MIME);  // (InlineMarkdown.h)
        const fs::path copiedFrom = links::holderOf(mime);
        std::vector<Element*> pasted;
        for (int i = 0; i < count; i++) {
            const std::string name = in.getNextObjectName();
            ElementPtr element;
            if (name == "Stroke") {
                element = std::make_unique<Stroke>();
            } else if (name == "Image") {
                element = std::make_unique<Image>();
            } else if (name == "TexImage") {
                element = std::make_unique<TexImage>();
            } else if (name == "Text") {
                element = std::make_unique<Text>();
            } else if (name == "Link") {
                element = std::make_unique<Link>();
            } else {
                throw InputStreamException("Unknown object " + name, __FILE__, __LINE__);
            }
            element->readSerialized(in);
            element->setGroup(pastedGroups.empty() ? 0 : pastedGroups[static_cast<size_t>(i)]);
            if (!pastedData.empty()) {
                element->setData(comments::withoutTie(pastedData[static_cast<size_t>(i)]));
            } else if (i < inlineMarks.size() && inlineMarks[i] == '1') {
                element->setData(md::withInlineMark({}));
            }
            links::carry(*element, copiedFrom, session.documentFile());  // (its links lead on from here too)
            pasted.push_back(element.get());
            undo->addElement(layer, element.get(), layer->indexOf(element.get()));
            sel->addElement(std::move(element), std::numeric_limits<Element::Index>::max());
        }
        {
            std::shared_lock lock(*doc);
            groups::renumber(pasted, *doc);
        }
        timeline::stampNew(pasted);  // (pasted elements are new: qt/docs/features/timeline.md)
        session.getUndoRedoHandler()->addUndoAction(std::move(undo));

        // Paste target: where the user asked for it, else the middle of the visible part of the page (upstream
        // XournalView::getPasteTarget); the middle of a selected sticky note
        const QPointF target = note && note->selected ? QPointF(note->look.rect.x + note->look.rect.width / 2,
                                                                note->look.rect.y + note->look.rect.height / 2)
                                                      : pastePoint(pNr);
        const double x = std::max(0.0, target.x() - sel->getWidth() / 2);
        const double y = std::max(0.0, target.y() - sel->getHeight() / 2);
        sel->moveSelection(x - sel->getXOnView(), y - sel->getYOnView());
        sel->mouseUp();
        setSelection(sel.release());
        if (note) {
            noteSelectionMade(page, before, layer);
        }
        return true;
    } catch (const std::exception& e) {
        g_warning("could not paste: %s", e.what());
        if (note) {
            restoreSelectedLayer(page, before);
        }
        return false;
    }
}

bool CanvasView::insertImage(const QByteArray& data, std::optional<QPointF> viewPos, std::optional<QSizeF> size,
                             const Image** inserted) {
    size_t pNr = viewPos ? layout.pageAt(viewController.viewToContent(*viewPos), viewController.zoom())
                                   .value_or(currentPageNo())
                         : currentPageNo();
    if (pNr >= pages.size() || data.isEmpty()) {
        return false;
    }
    // A sticky note takes it: the selected one, or the one where it goes (qt/docs/features/sticky-notes.md)
    std::optional<QPointF> point;
    {
        const double zoom = viewController.zoom();
        const QRectF pageRect = layout.pageRect(pNr, zoom);
        const QRectF visible = pageRect.intersected(viewController.visibleContentRect());
        point = ((viewPos ? viewController.viewToContent(*viewPos) : (visible.isEmpty() ? pageRect : visible).center()) -
                 pageRect.topLeft()) /
                zoom;
    }
    const auto note = noteTarget(pNr, point);
    if (note) {
        pNr = note->page;
    }
    const auto scope = actingScope(pNr);
    endTextEditing();
    clearSelection();
    auto img = std::make_unique<Image>();
    try {
        img->setImage(std::string(data.constData(), static_cast<size_t>(data.size())));
    } catch (const std::exception& e) {
        g_warning("Not an image: %s", e.what());
        return false;
    }
    const auto [w, h] = img->getNaturalSize();
    if (w <= 0 || h <= 0) {
        return false;
    }
    // Fit into the visible part of the page (and the page), centered there (upstream: automaticScaling).
    const double zoom = viewController.zoom();
    const QRectF pageRect = layout.pageRect(pNr, zoom);
    QRectF visible = pageRect.intersected(viewController.visibleContentRect());
    if (visible.isEmpty()) {
        visible = pageRect;
    }
    QRectF area((visible.topLeft() - pageRect.topLeft()) / zoom, visible.size() / zoom);
    if (note) {
        area = QRectF(note->look.rect.x, note->look.rect.y, note->look.rect.width, note->look.rect.height);
    }
    // (its own size on the page: a snip's, else a point a pixel)
    const double natural = size && size->width() > 0 ? size->width() / w : 1.0;
    const double scale = std::min({natural, area.width() * 0.8 / w, area.height() * 0.8 / h});
    const QPointF origin = area.center() - QPointF(w * scale / 2, h * scale / 2);
    img->setTransformation({scale, 0, 0, scale, {std::max(0.0, origin.x()), std::max(0.0, origin.y())}});
    timeline::stampNew(*img);

    PageRef page = pages[pNr]->getPage();
    Layer* layer = note ? note->note : page->getSelectedLayer();
    const Layer::Index before = note ? selectNoteLayer(page, layer) : 0;  // (dropped into the note)
    session.getUndoRedoHandler()->addUndoAction(std::make_unique<InsertUndoAction>(page, layer, img.get()));
    if (inserted) {
        *inserted = img.get();
    }
    auto sel = SelectionFactory::createFromFloatingElement(&session, page, layer, pages[pNr].get(), std::move(img));
    setSelection(sel.release());
    if (note) {
        noteSelectionMade(page, before, layer);
    }
    return true;
}

// --- the snip tool (Snip.h) ---------------------------------------------------------------------------------

bool CanvasView::snipBusy() const {
    return snipJob.valid() && snipJob.wait_for(std::chrono::seconds(0)) != std::future_status::ready;
}

bool CanvasView::snip(CanvasPage& canvasPage, const std::vector<xoj::util::Point<double>>& outline, bool rectangle) {
    const auto index = indexOf(&canvasPage);
    if (!index || outline.size() < 2 || snipBusy()) {
        return false;
    }
    double minX = outline.front().x, maxX = minX, minY = outline.front().y, maxY = minY;
    for (const auto& p: outline) {
        minX = std::min(minX, p.x);
        maxX = std::max(maxX, p.x);
        minY = std::min(minY, p.y);
        maxY = std::max(maxY, p.y);
    }
    Document* doc = session.getDocument();
    PageRef page = canvasPage.getPage();
    region::Request request;
    XojPdfPageSPtr pending;
    {
        std::shared_lock lock(*doc);
        const auto area = region::onPage(xoj::util::Rectangle<double>(minX, minY, maxX - minX, maxY - minY),
                                         page->getWidth(), page->getHeight());
        if (!area) {
            return false;
        }
        request.area = *area;
        if (page->getBackgroundType().isPdfPage()) {
            pending = rasterPendingPdfPage(page->getPdfPageNr());  // (a pasted page whose PDF is not merged yet)
        }
    }
    if (!rectangle && outline.size() >= 3) {
        request.outline = outline;
    }
    // At least what the screen shows, and the resolution chosen (200 dpi; within the size limit)
    const snip::Resolution sharpness = snip::resolution();
    const double asked = std::max(viewController.zoom() * dpr, snip::minDpi(sharpness) / 72.0);
    request.scale = region::scaleFor(request.area, viewController.zoom() * dpr, snip::minDpi(sharpness),
                                     snip::maxPixels(sharpness));
    const bool capped = request.scale < asked * 0.999;
    const int at = static_cast<int>(*index);
    snipJob = std::async(std::launch::async, [this, doc, page, request, pending, capped, at] {
        QImage image = region::renderImage(*doc, page, request, pending);
        const QRectF area(request.area.x, request.area.y, request.area.width, request.area.height);
        // (the view waits for this when it goes, so it is there to take it)
        QMetaObject::invokeMethod(
                this, [this, image = std::move(image), at, area, capped] { Q_EMIT snipped(image, at, area, capped); },
                Qt::QueuedConnection);
    });
    return true;
}

bool CanvasView::inkSweep(CanvasPage& canvasPage, const std::vector<xoj::util::Point<double>>& path, bool tapped) {
    const auto index = indexOf(&canvasPage);
    if (!index || path.empty()) {
        return false;
    }
    QPolygonF points;
    for (const auto& p: path) {
        points << QPointF(p.x, p.y);
        if (tapped) {
            break;
        }
    }
    Q_EMIT inkSwept(static_cast<int>(*index), points);
    return true;
}

void CanvasView::offerSnipLink(const QString& title, const QString& link, const Image* image, const PageRef& page,
                               const std::string& markdown) {
    snipLink = SnipLink{title, link, image, page, markdown};
    Q_EMIT snipLinkOffered(title);
}

bool CanvasView::addSnipLink() {
    if (!snipLink) {
        return false;
    }
    const SnipLink offer = std::move(*snipLink);
    snipLink.reset();
    const auto parsed = links::parse(offer.link);
    if (!parsed) {
        return false;
    }
    const links::Copied copied{offer.title, *parsed};
    if (!offer.markdown.empty()) {
        // In the Markdown being written: a Markdown link after the picture's (a paragraph of its own)
        if (!markdownEditor) {
            return false;
        }
        const size_t at = markdownEditor->text().find(offer.markdown);
        if (at == std::string::npos) {
            return false;
        }
        const size_t end = at + offer.markdown.size();
        const std::string text = "\n\n" + links::markdownFor(copied, session.documentFile()).toStdString();
        markdownEditor->applyEdit({end, end, text, end + text.size(), end + text.size()});
        return true;
    }
    // The picture: selected (as pasted), or on its page
    Document* doc = session.getDocument();
    std::optional<xoj::util::Rectangle<double>> box;
    if (const EditSelection* sel = getSelection(); sel && sel->getSourcePage() == offer.page) {
        for (const Element* e: sel->getElementsView()) {
            if (e == offer.image) {
                box = e->getBoundingBox();  // (the selection's rectangle has a margin)
            }
        }
    }
    size_t pNr = npos;
    double pageHeight = 0;
    {
        std::shared_lock lock(*doc);
        pNr = doc->indexOf(offer.page);
        if (pNr == npos) {
            return false;
        }
        pageHeight = offer.page->getHeight();
        for (const Layer* l: offer.page->getLayersView()) {
            for (const Element* e: l->getElementsView()) {
                if (!box && e == offer.image) {
                    box = e->getBoundingBox();
                }
            }
        }
    }
    if (!box) {
        return false;
    }
    // Under it, else (no room below) at its top right
    const QPointF onPage = box->y + box->height + 28 <= pageHeight ? QPointF(box->x, box->y + box->height + 4)
                                                                    : QPointF(box->x + box->width + 4, box->y);
    return addLinkMarker(links::markerText(copied, session.documentFile()), pNr, onPage);
}

std::optional<CanvasView::LinkTarget> CanvasView::linkAt(QPointF viewPos) const {
    // Port of XojPageView::displayLinkPopover (finding the link)
    const auto idx = layout.pageAt(viewController.viewToContent(viewPos), viewController.zoom());
    if (!idx) {
        return std::nullopt;
    }
    Document* doc = session.getDocument();
    XojPdfPageSPtr pdf;
    QPointF offset;  // where the PDF is on the page (space for notes)
    {
        std::shared_lock lock(*doc);
        PageRef page = doc->getPage(*idx);
        if (!page->getBackgroundType().isPdfPage()) {
            return std::nullopt;
        }
        pdf = doc->getPdfPage(page->getPdfPageNr());
        offset = notespace::offsetOf(*page);
    }
    if (!pdf) {
        return std::nullopt;
    }
    const double zoom = viewController.zoom();
    const QRectF pageRect = pageViewRect(*idx);
    const QPointF pt = (viewPos - pageRect.topLeft()) / zoom - offset;  // (on the PDF page)
    for (auto&& [rect, action]: pdf->getLinks()) {
        if (!(rect.x1 <= pt.x() && pt.x() <= rect.x2 && rect.y1 <= pt.y() && pt.y() <= rect.y2)) {
            continue;
        }
        LinkTarget t;
        t.viewRect = QRectF(pageRect.topLeft() + (QPointF(rect.x1, rect.y1) + offset) * zoom,
                            QSizeF(rect.x2 - rect.x1, rect.y2 - rect.y1) * zoom);
        auto dest = action->getDestination();
        if (!dest) {
            continue;
        }
        if (auto uri = dest->getURI()) {
            t.uri = QString::fromStdString(*uri);
        } else {
            t.pdfPage = static_cast<int>(dest->getPdfPage());
            std::shared_lock lock(*doc);
            const size_t page = doc->findPdfPage(dest->getPdfPage());
            t.page = page == npos ? -1 : static_cast<int>(page);
        }
        return t;
    }
    return std::nullopt;
}

// The columns of a PDF page: the text lines are grouped by the gaps between them (a gap of at least a twentieth of
// the page width separates two columns). Returns the one around the point.
std::optional<QRectF> CanvasView::textColumnAt(size_t index, QPointF pagePoint) const {
    Document* doc = session.getDocument();
    XojPdfPageSPtr pdf;
    double width = 0;
    double height = 0;
    QPointF offset;
    {
        std::shared_lock lock(*doc);
        if (index >= doc->getPageCount()) {
            return std::nullopt;
        }
        PageRef page = doc->getPage(index);
        if (!page->getBackgroundType().isPdfPage()) {
            return std::nullopt;
        }
        pdf = doc->getPdfPage(page->getPdfPageNr());
        // (the slide: the PDF page, without the space for notes around it)
        const QSizeF slide = notespace::slideSize(*page);
        width = slide.width();
        height = slide.height();
        offset = notespace::offsetOf(*page);
    }
    if (!pdf || width <= 0) {
        return std::nullopt;
    }
    pagePoint -= offset;  // (on the PDF page)
    const auto lines = pdf->selectTextLines(XojPdfRectangle(0, 0, width, height), XojPdfPageSelectionStyle::Line);
    if (lines.rects.size() < 4) {
        return std::nullopt;  // hardly a text page
    }
    // Which parts of the width are covered by text at all
    std::vector<std::pair<double, double>> spans;
    for (const XojPdfRectangle& r: lines.rects) {
        const double x1 = std::min(r.x1, r.x2);
        const double x2 = std::max(r.x1, r.x2);
        if (x2 - x1 > 1) {
            spans.emplace_back(x1, x2);
        }
    }
    std::sort(spans.begin(), spans.end());
    const double gap = width / 20;
    std::vector<std::pair<double, double>> columns;
    for (const auto& [x1, x2]: spans) {
        if (!columns.empty() && x1 <= columns.back().second + gap) {
            columns.back().second = std::max(columns.back().second, x2);
        } else {
            columns.emplace_back(x1, x2);
        }
    }
    if (columns.size() < 2) {
        return std::nullopt;  // one block of text: nothing to pick out
    }
    for (const auto& [x1, x2]: columns) {
        if (pagePoint.x() < x1 - gap || pagePoint.x() > x2 + gap) {
            continue;
        }
        // The lines of this column give its top and bottom
        double top = height;
        double bottom = 0;
        for (const XojPdfRectangle& r: lines.rects) {
            const double cx = (r.x1 + r.x2) / 2;
            if (cx >= x1 && cx <= x2) {
                top = std::min({top, r.y1, r.y2});
                bottom = std::max({bottom, r.y1, r.y2});
            }
        }
        if (bottom > top) {
            return QRectF(x1, top, x2 - x1, bottom - top).translated(offset);
        }
    }
    return std::nullopt;
}

void CanvasView::doubleTapAt(QPointF viewPos) {
    if (viewController.rotated()) {
        // Turned: two taps turn it upright again, the point tapped staying where it is
        // (qt/docs/features/canvas-rotation.md)
        resetRotation(viewController.viewToScreen(viewPos));
        return;
    }
    const auto idx = layout.pageAt(viewController.viewToContent(viewPos), viewController.zoom());
    if (!idx) {
        return;
    }
    const QRectF pageRect = pageViewRect(*idx);
    const double zoom = viewController.zoom();
    const QPointF onPage((viewPos.x() - pageRect.x()) / zoom, (viewPos.y() - pageRect.y()) / zoom);
    // Zoomed in already: back to the whole page (presenting: filling the screen again)
    if (pageRect.width() > viewController.viewSize().width() * 1.05) {
        if (presenting) {
            viewController.fitPresentedPage(*idx);
        } else {
            viewController.fitPage(*idx, true);
        }
        return;
    }
    if (const auto column = textColumnAt(*idx, onPage)) {
        viewController.zoomToPageRect(*idx, QRectF(column->x(), std::max(0.0, onPage.y() - 40), column->width(),
                                                   column->height()));
        return;
    }
    viewController.fitWidth(*idx);
}

bool CanvasView::toggleMarkdownCheckBox(CanvasPage& page, double x, double y) {
    Document* doc = session.getDocument();
    const PageRef p = page.getPage();
    Layer* layer = nullptr;
    const Text* hit = nullptr;
    std::optional<size_t> mark;
    {
        std::shared_lock lock(*doc);
        // The page's Markdown layer, or the sticky note there (it lies on top; its text only where the note is)
        const Layer* note = sticky::noteAt(*p, x, y);
        layer = note ? (sticky::openNoteAt(*p, x, y) ? const_cast<Layer*>(note) : nullptr) : md::markdownLayer(p);
        if (!layer || !layer->isVisible()) {
            return false;
        }
        for (const Element* e: layer->getElementsView()) {
            const auto* text = static_cast<const Text*>(e);
            if (e->getType() == ELEMENT_TEXT && text->isMarkdown() && !text->isInEditing()) {
                if (const auto m = md::checkBoxAt(*text, x, y)) {
                    hit = text;
                    mark = m;
                }
                if (const auto url = md::imageButtonAt(*text, x, y)) {
                    // (a web picture's "Load image": the UI asks, then fetches it)
                    lock.unlock();
                    Q_EMIT imageLoadRequested(QString::fromStdString(*url));
                    return true;
                }
            }
        }
    }
    if (!hit) {
        return false;
    }
    if (session.keepsSource()) {
        // (the text is written beside the pages: a step of its editor)
        const auto idx = indexOf(&page);
        const auto at = idx ? MarkdownFile::offsetOf(session, *idx, *mark) : std::nullopt;
        if (at) {
            session.setSourceText(md::toggledTask(session.currentText(), *at));
        }
        return at.has_value();
    }
    // The box again with the task switched (the same length: pages and other boxes stay as they are)
    auto switched = hit->cloneText();
    switched->setText(md::toggledTask(hit->getText(), *mark));
    Text* now = switched.get();
    ElementPtr before;
    {
        std::unique_lock lock(*doc);
        auto [old, index] = layer->removeElement(hit);
        before = std::move(old);
        layer->insertElement(std::move(switched), index);
    }
    session.getUndoRedoHandler()->addUndoAction(std::make_unique<TextBoxUndoAction>(p, layer, now, std::move(before)));
    p->firePageChanged();
    if (const auto idx = indexOf(&page)) {
        session.firePageChanged(*idx);
    }
    return true;
}

bool CanvasView::tapAt(QPointF viewPos) {
    // Replaying: a tap on what is shown goes to the moment it was written (nothing else is changed)
    if (replayState) {
        if (const auto at = replayTimeAt(viewPos)) {
            Q_EMIT replayTapped(*at);
            return true;
        }
    }
    // The check-box stamp is armed: it goes where the tap is (TodoStamp.h)
    if (CanvasPage* page = todostamp::isArmed() && !isReadingOnly() && !session.isReadOnly() ? pageAt(viewPos) : nullptr) {
        if (const auto idx = indexOf(page)) {
            const QRectF r = pageViewRect(*idx);
            const double zoom = viewController.zoom();
            if (addTodoStamp(*idx, QPointF((viewPos.x() - r.x()) / zoom, (viewPos.y() - r.y()) / zoom))) {
                todostamp::stamped();
                return true;
            }
        }
    }
    // A covering sticky note: it peeks, or covers again
    if (CanvasPage* page = pageAt(viewPos)) {
        if (const auto idx = indexOf(page)) {
            const QRectF r = pageViewRect(*idx);
            const double zoom = viewController.zoom();
            if (stickyNotes->tapCover(*page, (viewPos.x() - r.x()) / zoom, (viewPos.y() - r.y()) / zoom)) {
                return true;
            }
        }
    }
    // A task's check box in a Markdown text: switched (not in a document shown for reading only)
    if (CanvasPage* page = isReadingOnly() ? nullptr : pageAt(viewPos)) {
        if (const auto idx = indexOf(page)) {
            const QRectF r = pageViewRect(*idx);
            const double zoom = viewController.zoom();
            if (toggleMarkdownCheckBox(*page, (viewPos.x() - r.x()) / zoom, (viewPos.y() - r.y()) / zoom)) {
                return true;
            }
        }
    }
    // A web address in a text on the page comes first: it lies on top of the PDF
    // (the source of a .md being written: a tap puts the cursor into an address, as into any other text; Ctrl + click
    // follows it)
    if (auto text = textMode() && session.isTextSource() ? std::nullopt : textLinkAt(viewPos)) {
        Q_EMIT linkTapped(text->uri, text->page, viewController.viewToScreen(text->viewRect));
        return true;
    }
    if (auto link = linkAt(viewPos)) {
        Q_EMIT linkTapped(link->uri, link->page, viewController.viewToScreen(link->viewRect));
        return true;
    }
    // A text file edited: a tap puts the cursor there
    if (CanvasPage* page = textMode() ? pageAt(viewPos) : nullptr) {
        if (const auto idx = indexOf(page)) {
            const QRectF r = pageViewRect(*idx);
            const double zoom = viewController.zoom();
            textPress(*page, (viewPos.x() - r.x()) / zoom, (viewPos.y() - r.y()) / zoom);
            return true;
        }
    }
    // The pages of a Typst file: the window goes to what made this place. The tap is not taken by it: with a second
    // one it is a double tap, as on any page.
    if ((session.keepsSource() || sourceLinked) && !isReadingOnly()) {
        if (const auto idx = layout.pageAt(viewController.viewToContent(viewPos), viewController.zoom())) {
            const QRectF r = pageViewRect(*idx);
            Q_EMIT typesetTapped(static_cast<int>(*idx), (viewPos - r.topLeft()) / viewController.zoom());
        }
    }
    return false;
}

bool CanvasView::showsPlace(size_t page, const QRectF& rect) const {
    if (page >= pages.size()) {
        return false;
    }
    const QPointF at = pageViewRect(page).topLeft() + rect.center() * viewController.zoom();
    return QRectF(QPointF(0, 0), viewController.viewSize()).contains(at);
}

std::optional<CanvasView::LinkTarget> CanvasView::textLinkAt(QPointF viewPos) const {
    const auto idx = layout.pageAt(viewController.viewToContent(viewPos), viewController.zoom());
    if (!idx) {
        return std::nullopt;
    }
    const QRectF pageRect = pageViewRect(*idx);
    const double zoom = viewController.zoom();
    const QPointF onPage((viewPos.x() - pageRect.x()) / zoom, (viewPos.y() - pageRect.y()) / zoom);
    Document* doc = session.getDocument();
    std::shared_lock lock(*doc);
    const PageRef page = doc->getPage(*idx);
    if (!page) {
        return std::nullopt;
    }
    for (const Layer* layer: page->getLayersView()) {
        if (!layer->isVisible()) {
            continue;
        }
        for (const Element* element: layer->getElementsView()) {
            if (element->getType() != ELEMENT_TEXT) {
                continue;
            }
            const auto* text = static_cast<const Text*>(element);
            if (text->isMarkdown()) {
                // A Markdown box: the links of what is drawn (not of the source)
                if (const auto hit = md::linkAt(*text, onPage.x(), onPage.y())) {
                    LinkTarget target;
                    target.pdfPage = -1;
                    target.page = -1;
                    target.uri = QString::fromStdString(hit->target);
                    if (hit->wiki) {
                        target.uri = QStringLiteral("[[%1]]").arg(target.uri);  // (a name to look for: AppLinks.cpp)
                    }
                    if (target.uri.startsWith(QLatin1String("#Page:"))) {  // a page of this document
                        target.page = target.uri.mid(6).toInt() - 1;
                        target.uri.clear();
                    }
                    target.viewRect = QRectF(pageRect.x() + hit->x * zoom, pageRect.y() + hit->y * zoom,
                                             hit->width * zoom, hit->height * zoom);
                    return target;
                }
                continue;
            }
            const auto& box = text->getBoundingBox();
            if (onPage.x() < box.x || onPage.x() > box.x + box.width || onPage.y() < box.y ||
                onPage.y() > box.y + box.height) {
                continue;
            }
            const auto links = xoj::util::findLinks(text->getText());
            if (links.empty()) {
                continue;
            }
            // Which line was tapped: the links of that line come first (a text has one font and one size)
            const auto lineCount = static_cast<size_t>(
                    1 + std::count(text->getText().begin(), text->getText().end(), '\n'));
            const double lineHeight = box.height / static_cast<double>(lineCount);
            const auto line = static_cast<size_t>((onPage.y() - box.y) / std::max(1.0, lineHeight));
            size_t newlines = 0;
            for (const auto& link: links) {
                const auto before = static_cast<size_t>(
                        std::count(text->getText().begin(),
                                   text->getText().begin() + static_cast<std::ptrdiff_t>(link.start), '\n'));
                newlines = before;
                if (before == line || links.size() == 1) {
                    LinkTarget target;
                    target.uri = QString::fromStdString(link.uri);
                    target.pdfPage = -1;
                    target.page = link.page > 0 ? link.page - 1 : -1;  // a page of this document
                    target.viewRect = QRectF(pageRect.x() + box.x * zoom,
                                             pageRect.y() + (box.y + static_cast<double>(before) * lineHeight) * zoom,
                                             box.width * zoom, lineHeight * zoom);
                    return target;
                }
            }
            (void)newlines;
        }
    }
    return std::nullopt;
}

std::vector<LinkSpot> CanvasView::findLinkSpots(size_t index) const {
    // The same links as textLinkAt and linkAt, all at once: the texts' first (they lie on top of the PDF)
    std::vector<LinkSpot> spots;
    Document* doc = session.getDocument();
    XojPdfPageSPtr pdf;
    QPointF offset;  // where the PDF is on the page (space for notes)
    {
        std::shared_lock lock(*doc);
        if (index >= doc->getPageCount()) {
            return spots;
        }
        const PageRef page = doc->getPage(index);
        for (const Layer* layer: page->getLayersView()) {
            if (!layer->isVisible()) {
                continue;
            }
            for (const Element* element: layer->getElementsView()) {
                if (element->getType() != ELEMENT_TEXT) {
                    continue;
                }
                const auto* text = static_cast<const Text*>(element);
                if (text->isMarkdown()) {
                    for (const md::LinkHit& hit: md::linkBoxes(*text)) {
                        LinkSpot spot;
                        spot.rect = QRectF(hit.x, hit.y, hit.width, hit.height);
                        spot.uri = QString::fromStdString(hit.target);
                        if (hit.wiki) {
                            spot.uri = QStringLiteral("[[%1]]").arg(spot.uri);  // (as textLinkAt)
                        }
                        if (spot.uri.startsWith(QLatin1String("#Page:"))) {
                            spot.page = spot.uri.mid(6).toInt() - 1;
                            spot.uri.clear();
                        }
                        spots.push_back(std::move(spot));
                    }
                    continue;
                }
                const auto links = xoj::util::findLinks(text->getText());
                if (links.empty()) {
                    continue;
                }
                // As textLinkAt: a text has one font and one size, so its lines are equally high; a line holds the
                // first link on it, and a text with one link is that link all over
                const auto& box = text->getBoundingBox();
                const std::string& str = text->getText();
                const auto lineCount = static_cast<size_t>(1 + std::count(str.begin(), str.end(), '\n'));
                const double lineHeight = box.height / static_cast<double>(lineCount);
                std::vector<bool> taken(lineCount, false);
                for (const auto& link: links) {
                    const auto line = static_cast<size_t>(
                            std::count(str.begin(), str.begin() + static_cast<std::ptrdiff_t>(link.start), '\n'));
                    if (line >= lineCount || taken[line]) {
                        continue;
                    }
                    taken[line] = true;
                    LinkSpot spot;
                    spot.uri = QString::fromStdString(link.uri);
                    spot.page = link.page > 0 ? link.page - 1 : -1;
                    spot.rect = links.size() == 1 ? QRectF(box.x, box.y, box.width, box.height)
                                                  : QRectF(box.x, box.y + static_cast<double>(line) * lineHeight,
                                                           box.width, lineHeight);
                    spots.push_back(std::move(spot));
                }
            }
        }
        if (page->getBackgroundType().isPdfPage()) {
            pdf = doc->getPdfPage(page->getPdfPageNr());
            offset = notespace::offsetOf(*page);
        }
    }
    if (pdf) {
        for (auto&& [rect, action]: pdf->getLinks()) {
            auto dest = action ? action->getDestination() : nullptr;
            if (!dest) {
                continue;
            }
            LinkSpot spot;
            spot.rect = QRectF(QPointF(rect.x1, rect.y1) + offset, QSizeF(rect.x2 - rect.x1, rect.y2 - rect.y1));
            if (auto uri = dest->getURI()) {
                spot.uri = QString::fromStdString(*uri);
            } else {
                spot.pdfPage = static_cast<int>(dest->getPdfPage());
            }
            spots.push_back(std::move(spot));
        }
    }
    return spots;
}

std::optional<CanvasView::LinkHover> CanvasView::hoverLinkAt(QPointF viewPos) {
    const auto idx = layout.pageAt(viewController.viewToContent(viewPos), viewController.zoom());
    if (!idx || *idx >= pages.size()) {
        return std::nullopt;
    }
    CanvasPage& page = *pages[*idx];
    if (!page.linkSpots()) {
        ++linkSearches;
        page.setLinkSpots(findLinkSpots(*idx));
    }
    const QRectF pageRect = pageViewRect(*idx);
    const double zoom = viewController.zoom();
    const QPointF onPage = (viewPos - pageRect.topLeft()) / zoom;
    const std::vector<LinkSpot>& spots = *page.linkSpots();
    for (size_t i = 0; i < spots.size(); ++i) {
        const LinkSpot& spot = spots[i];
        // (inclusive edges, as the tap's test)
        if (onPage.x() < spot.rect.left() || onPage.x() > spot.rect.right() || onPage.y() < spot.rect.top() ||
            onPage.y() > spot.rect.bottom()) {
            continue;
        }
        LinkHover hover;
        hover.id = {&page, i};
        hover.target.uri = spot.uri;
        hover.target.page = spot.page;
        hover.target.pdfPage = spot.pdfPage;
        hover.target.viewRect = QRectF(pageRect.topLeft() + spot.rect.topLeft() * zoom, spot.rect.size() * zoom);
        if (spot.pdfPage >= 0) {
            Document* doc = session.getDocument();
            std::shared_lock lock(*doc);
            const size_t p = doc->findPdfPage(static_cast<size_t>(spot.pdfPage));
            hover.target.page = p == npos ? -1 : static_cast<int>(p);
        }
        const CanvasTextInput* editor = getTextInput();
        hover.editing = textMode() || (editor && &editor->getPage() == &page && editor->contains(onPage.x(), onPage.y()));
        return hover;
    }
    return std::nullopt;
}

bool CanvasView::followLinkAt(QPointF viewPos) {
    if (const auto hover = hoverLinkAt(viewPos)) {
        Q_EMIT linkTapped(hover->target.uri, hover->target.page, viewController.viewToScreen(hover->target.viewRect));
        return true;
    }
    return false;
}

std::optional<CanvasView::MathError> CanvasView::mathErrorAt(QPointF viewPos) const {
    const auto idx = layout.pageAt(viewController.viewToContent(viewPos), viewController.zoom());
    if (!idx) {
        return std::nullopt;
    }
    const QRectF pageRect = pageViewRect(*idx);
    const double zoom = viewController.zoom();
    const QPointF onPage((viewPos.x() - pageRect.x()) / zoom, (viewPos.y() - pageRect.y()) / zoom);
    Document* doc = session.getDocument();
    std::shared_lock lock(*doc);
    const PageRef page = doc->getPage(*idx);
    if (!page) {
        return std::nullopt;
    }
    for (const Layer* layer: page->getLayersView()) {
        if (!layer->isVisible() || !md::holdsBoxes(*layer)) {
            continue;
        }
        for (const Element* element: layer->getElementsView()) {
            if (element->getType() != ELEMENT_TEXT || !static_cast<const Text*>(element)->isMarkdown()) {
                continue;
            }
            const auto hit = md::mathAt(*static_cast<const Text*>(element), onPage.x(), onPage.y());
            if (hit && !hit->span.error.empty()) {
                return MathError{QString::fromStdString(hit->span.error),
                                 QRectF(pageRect.x() + hit->rect.x * zoom, pageRect.y() + hit->rect.y * zoom,
                                        hit->rect.width * zoom, hit->rect.height * zoom)};
            }
        }
    }
    return std::nullopt;
}

// --- PDF text ----------------------------------------------------------------------------------------------------

bool CanvasView::hasPdfTextSelection() const {
    return textSelection->active() || (pdfSelection && pdfSelection->isFinalized());
}

bool CanvasView::tellTextSelection(bool selected) {
    if (!selected) {
        Q_EMIT pdfTextSelectionCleared();
        return false;
    }
    // Like upstream: the selected text becomes the primary selection (middle click paste).
    if (QClipboard* cb = QGuiApplication::clipboard(); cb->supportsSelection()) {
        cb->setText(QString::fromStdString(textSelection->text()), QClipboard::Selection);
    }
    Q_EMIT pdfTextSelected(viewController.viewToScreen(textSelection->box()));
    return true;
}

void CanvasView::textFileChanged() {
    if (textSelection->clear()) {
        Q_EMIT pdfTextSelectionCleared();
        Q_EMIT updateRequested();
    }
}

void CanvasView::clearPdfTextSelection() {
    textFileChanged();
    if (!pdfSelection) {
        return;
    }
    if (pdfSelectionPage) {
        pdfSelectionPage->removeOverlayViewsOf(pdfSelection.get());
    }
    pdfSelection.reset();
    pdfSelectionPage = nullptr;
    Q_EMIT pdfTextSelectionCleared();
    Q_EMIT updateRequested();
}

bool CanvasView::selectPdfTextAt(QPointF viewPos, bool wholeLine) {
    if (readsTextFile()) {
        return tellTextSelection(textSelection->selectAt(viewPos, wholeLine));
    }
    const auto idx = layout.pageAt(viewController.viewToContent(viewPos), viewController.zoom());
    if (!idx || *idx >= pages.size()) {
        return false;
    }
    CanvasPage& page = *pages[*idx];
    const QRectF pageRect = pageViewRect(*idx);
    const double zoom = viewController.zoom();
    const QPointF onPage((viewPos.x() - pageRect.x()) / zoom, (viewPos.y() - pageRect.y()) / zoom);
    pdfTextPress(page, onPage.x(), onPage.y());
    if (!pdfSelection) {
        return false;
    }
    const auto style = wholeLine ? XojPdfPageSelectionStyle::Line : XojPdfPageSelectionStyle::Word;
    pdfSelection->currentPos(onPage.x(), onPage.y(), style);
    return finishPdfSelection(page, style, false);  // a long press selects, it does not mark
}

bool CanvasView::selectPdfTextBetween(QPointF from, QPointF to) {
    if (readsTextFile()) {
        return tellTextSelection(textSelection->selectBetween(from, to));
    }
    const auto idx = layout.pageAt(viewController.viewToContent(from), viewController.zoom());
    if (!idx || *idx >= pages.size()) {
        return false;
    }
    CanvasPage& page = *pages[*idx];
    const QRectF pageRect = pageViewRect(*idx);
    const double zoom = viewController.zoom();
    pdfTextPress(page, (from.x() - pageRect.x()) / zoom, (from.y() - pageRect.y()) / zoom);
    if (!pdfSelection) {
        return false;
    }
    pdfSelection->currentPos((to.x() - pageRect.x()) / zoom, (to.y() - pageRect.y()) / zoom,
                             XojPdfPageSelectionStyle::Linear);
    return finishPdfSelection(page, XojPdfPageSelectionStyle::Linear, false);
}

bool CanvasView::dragPdfSelection(QPointF viewPos, bool startEnd) {
    if (textSelection->active()) {
        return textSelection->drag(viewPos, startEnd) && tellTextSelection(true);
    }
    if (!pdfSelection || !pdfSelectionPage) {
        return false;
    }
    const auto idx = indexOf(pdfSelectionPage);
    if (!idx) {
        return false;
    }
    const QRectF ends = pdfSelectionEnds();
    if (ends.isNull()) {
        return false;
    }
    const QRectF pageRect = pageViewRect(*idx);
    const double zoom = viewController.zoom();
    // The end that is not dragged stays where it is, the dragged one follows the finger
    const QPointF anchorView = startEnd ? ends.bottomRight() : ends.topLeft();
    const QPointF anchor((anchorView.x() - pageRect.x()) / zoom, (anchorView.y() - pageRect.y()) / zoom);
    const QPointF head((viewPos.x() - pageRect.x()) / zoom, (viewPos.y() - pageRect.y()) / zoom);
    CanvasPage& page = *pdfSelectionPage;
    pdfTextPress(page, anchor.x(), anchor.y());
    if (!pdfSelection) {
        return false;
    }
    pdfSelection->currentPos(head.x(), head.y(), XojPdfPageSelectionStyle::Linear);
    return finishPdfSelection(page, XojPdfPageSelectionStyle::Linear, false);
}

std::string CanvasView::selectedPdfText() const {
    if (textSelection->active()) {
        return textSelection->text();
    }
    return pdfSelection && pdfSelection->isFinalized() ? pdfSelection->getSelectedText() : std::string();
}

QString CanvasView::selectedText() const {
    if (hasPdfTextSelection()) {
        return QString::fromStdString(selectedPdfText());
    }
    if (markdownEditor) {
        return markdownEditor->selectedText();
    }
    if (textEditor) {
        return textEditor->selectedText();
    }
    return {};
}

/// The selected text in the coordinates of its page (points); empty when nothing is selected.
static QRectF selectedTextOnPage(const PdfElemSelection* selection) {
    QRectF box;
    if (!selection) {
        return box;
    }
    for (const XojPdfRectangle& r: selection->getSelectedTextRects()) {
        box |= QRectF(QPointF(std::min(r.x1, r.x2), std::min(r.y1, r.y2)),
                      QPointF(std::max(r.x1, r.x2), std::max(r.y1, r.y2)));
    }
    return box;
}

QRectF CanvasView::pdfSelectionBox() const {
    if (textSelection->active()) {
        return textSelection->box();
    }
    if (!hasPdfTextSelection() || !pdfSelectionPage) {
        return {};
    }
    const auto idx = indexOf(pdfSelectionPage);
    const QRectF onPage = selectedTextOnPage(pdfSelection.get());
    if (!idx || onPage.isNull()) {
        return {};
    }
    const double zoom = viewController.zoom();
    const QRectF pageRect = pageViewRect(*idx);
    return QRectF(pageRect.topLeft() + onPage.topLeft() * zoom, onPage.size() * zoom);
}

void CanvasView::scrollToPdfSelection() {
    // (a little air around it, so it does not sit right at the edge)
    if (textSelection->active()) {
        const auto [page, part] = textSelection->firstPart();
        viewController.scrollToPageRect(page, part.adjusted(-20, -40, 20, 40));
        return;
    }
    if (!hasPdfTextSelection() || !pdfSelectionPage) {
        return;
    }
    const auto idx = indexOf(pdfSelectionPage);
    const QRectF onPage = selectedTextOnPage(pdfSelection.get());
    if (!idx || onPage.isNull()) {
        return;
    }
    viewController.scrollToPageRect(*idx, onPage.adjusted(-20, -40, 20, 40));
}

bool CanvasView::pdfTextSelectionContains(QPointF viewPos) const {
    if (textSelection->active()) {
        return textSelection->contains(viewPos);
    }
    if (!hasPdfTextSelection() || !pdfSelectionPage) {
        return false;
    }
    const auto idx = indexOf(pdfSelectionPage);
    if (!idx) {
        return false;
    }
    const QRectF pageRect = pageViewRect(*idx);
    const double zoom = viewController.zoom();
    constexpr double MARGIN = 6;  // a little around the letters, so the edge of a word still counts as on it
    for (const XojPdfRectangle& r: pdfSelection->getSelectedTextRects()) {
        const QRectF onPage(QPointF(std::min(r.x1, r.x2), std::min(r.y1, r.y2)),
                            QPointF(std::max(r.x1, r.x2), std::max(r.y1, r.y2)));
        const QRectF onView(pageRect.topLeft() + onPage.topLeft() * zoom, onPage.size() * zoom);
        if (onView.adjusted(-MARGIN, -MARGIN, MARGIN, MARGIN).contains(viewPos)) {
            return true;
        }
    }
    return false;
}

QRectF CanvasView::pdfSelectionEnds() const {
    if (textSelection->active()) {
        return textSelection->ends();
    }
    if (!pdfSelection || !pdfSelectionPage) {
        return {};
    }
    const auto& rects = pdfSelection->getSelectedTextRects();
    if (rects.empty()) {
        return {};
    }
    const auto idx = indexOf(pdfSelectionPage);
    if (!idx) {
        return {};
    }
    const QRectF pageRect = pageViewRect(*idx);
    const double zoom = viewController.zoom();
    const XojPdfRectangle& first = rects.front();
    const XojPdfRectangle& last = rects.back();
    // topLeft: where the selection begins, bottomRight: where it ends (the handles sit there)
    return QRectF(QPointF(pageRect.x() + std::min(first.x1, first.x2) * zoom,
                          pageRect.y() + std::min(first.y1, first.y2) * zoom),
                  QPointF(pageRect.x() + std::max(last.x1, last.x2) * zoom,
                          pageRect.y() + std::max(last.y1, last.y2) * zoom));
}

bool CanvasView::playAt(CanvasPage& page, double x, double y) {
    std::optional<audio::Hit> hit;
    {
        std::shared_lock lock(*session.getDocument());
        hit = audio::hitAt(*page.getPage(), x, y);
    }
    if (!hit) {
        return false;
    }
    Q_EMIT playRequested(QString::fromStdString(hit->name), static_cast<qint64>(hit->ts));
    return true;
}

void CanvasView::pdfTextPress(CanvasPage& page, double x, double y) {
    clearPdfTextSelection();
    if (readsTextFile()) {
        textSelectionFrom = pageViewRect(*indexOf(&page)).topLeft() + QPointF(x, y) * viewController.zoom();
        return;
    }
    if (page.getPage()->getPdfPageNr() == npos) {
        return;  // no PDF on this page
    }
    const auto scope = actingScope(indexOf(&page));  // (it takes its PDF page from the current page)
    pdfSelection = std::make_unique<PdfElemSelection>(x, y, &session);
    pdfSelectionPage = &page;
    page.addOverlayView(std::make_unique<xoj::view::PdfElementSelectionView>(
            pdfSelection.get(), &page, session.getSettings()->getSelectionColor()));
}

void CanvasView::pdfTextMove(CanvasPage& page, double x, double y) {
    if (readsTextFile()) {
        const QPointF to = pageViewRect(*indexOf(&page)).topLeft() + QPointF(x, y) * viewController.zoom();
        selectPdfTextBetween(textSelectionFrom, to);
        return;
    }
    if (pdfSelection && pdfSelectionPage == &page && !pdfSelection->isFinalized()) {
        pdfSelection->currentPos(x, y,
                                 PdfElemSelection::selectionStyleForToolType(session.getToolHandler()->getToolType()));
    }
}

void CanvasView::pdfTextRelease(CanvasPage& page) {
    if (!pdfSelection || pdfSelectionPage != &page || pdfSelection->isFinalized()) {
        return;
    }
    finishPdfSelection(page, PdfElemSelection::selectionStyleForToolType(session.getToolHandler()->getToolType()));
}

bool CanvasView::finishPdfSelection(CanvasPage& page, XojPdfPageSelectionStyle style, bool mark) {
    if (!pdfSelection || pdfSelectionPage != &page) {
        return false;
    }
    {
    if (!pdfSelection->finalizeSelectionAndRepaint(style)) {
        clearPdfTextSelection();  // no text there
        return false;
    }
    }
    // Like upstream: the selected text becomes the primary selection (middle click paste).
    if (QClipboard* cb = QGuiApplication::clipboard(); cb->supportsSelection()) {
        cb->setText(QString::fromStdString(pdfSelection->getSelectedText()), QClipboard::Selection);
    }
    if (mark && pdfTextMode != PdfTextMode::Select && !isReadingOnly()) {
        markPdfText(pdfTextMode);  // the tool marks right away: no extra tap
        return true;
    }
    // Where to show the actions: around the selected text.
    QRectF box;
    const double zoom = viewController.zoom();
    const QRectF pageRect = pageViewRect(*indexOf(&page));
    for (const auto& r: pdfSelection->getSelectedTextRects()) {
        box |= QRectF(QPointF(std::min(r.x1, r.x2), std::min(r.y1, r.y2)), QPointF(std::max(r.x1, r.x2), std::max(r.y1, r.y2)));
    }
    Q_EMIT pdfTextSelected(viewController.viewToScreen(QRectF(pageRect.topLeft() + box.topLeft() * zoom, box.size() * zoom)));
    return true;
}

bool CanvasView::markPdfText(PdfTextMode mode) { return !markSelectedText(mode).empty(); }

std::vector<Stroke*> CanvasView::markSelectedText(PdfTextMode mode) {
    // Port of PdfFloatingToolbox::createStrokes: marker strokes over the selected text lines.
    if (!pdfSelection || !hasPdfTextSelection() || mode == PdfTextMode::Select || isReadingOnly()) {
        return {};
    }
    const auto textRects = pdfSelection->getSelectedTextRects();
    CanvasPage* page = pdfSelectionPage;
    clearPdfTextSelection();
    if (textRects.empty() || !page) {
        return {};
    }
    ToolHandler* th = session.getToolHandler();
    const bool highlight = mode == PdfTextMode::Highlight;
    // Highlight in the chosen highlight color (else the highlighter's), lines in the pen's color.
    const Color color = highlight && pdfHighlightColor ? *pdfHighlightColor
                                                       : th->getTool(highlight ? TOOL_HIGHLIGHTER : TOOL_PEN).getColor();
    const int opacity = highlight ? th->getSelectPDFTextMarkerOpacity() : 230;
    PageRef pageRef = page->getPage();
    Layer* layer = pageRef->getSelectedLayer();
    Range dirty;
    std::vector<ElementPtr> strokes;
    for (const XojPdfRectangle& rect: textRects) {
        const double top = std::min(rect.y1, rect.y2), bottom = std::max(rect.y1, rect.y2);
        const double h = mode == PdfTextMode::Underline ? bottom : (top + bottom) / 2;
        const double w = highlight ? std::abs(rect.y2 - rect.y1) : 1;
        auto stroke = std::make_unique<Stroke>();
        stroke->setColor(color);
        stroke->setFill(opacity);
        stroke->setToolType(StrokeTool::HIGHLIGHTER);
        stroke->setWidth(w);
        stroke->addPoint(Point(rect.x1, h, -1));
        stroke->addPoint(Point(rect.x2, h, -1));
        stroke->setStrokeCapStyle(StrokeCapStyle::BUTT);
        timeline::stampNew(*stroke);
        dirty.addPoint(rect.x1, h - 0.5 * w);
        dirty.addPoint(rect.x2, h + 0.5 * w);
        strokes.push_back(std::move(stroke));
    }
    std::vector<const Element*> ptrs;
    std::vector<Stroke*> made;
    Document* doc = session.getDocument();
    doc->lock();
    for (auto&& st: strokes) {
        ptrs.push_back(st.get());
        made.push_back(static_cast<Stroke*>(st.get()));
        layer->addElement(std::move(st));
    }
    doc->unlock();
    pageRef->fireElementsChanged(ptrs, dirty);
    auto undo = std::make_unique<GroupUndoAction>();
    for (const Element* e: ptrs) {
        undo->addAction(std::make_unique<InsertUndoAction>(pageRef, layer, e));
    }
    session.getUndoRedoHandler()->addUndoAction(std::move(undo));
    return made;
}

bool CanvasView::drawGeometryMarks(double spacingCm) {
    const auto lines = geometry.marks(spacingCm);
    CanvasPage* page = geometry.page();
    if (lines.empty() || !page) {
        return false;
    }
    PageRef pageRef = page->getPage();
    Layer* layer = pageRef->getSelectedLayer();
    ToolHandler* th = session.getToolHandler();
    const Tool& pen = th->getTool(TOOL_PEN);
    const double width = th->isCustomThicknessActive(TOOL_PEN) && th->getCustomThickness(TOOL_PEN) > 0
                                 ? th->getCustomThickness(TOOL_PEN)
                                 : pen.getThickness(pen.getSize());
    Range dirty;
    std::vector<ElementPtr> strokes;
    for (const auto& [from, to]: lines) {
        auto stroke = std::make_unique<Stroke>();
        stroke->setColor(pen.getColor());
        stroke->setToolType(StrokeTool::PEN);
        stroke->setWidth(width);
        stroke->addPoint(Point(from.x(), from.y(), -1));
        stroke->addPoint(Point(to.x(), to.y(), -1));
        timeline::stampNew(*stroke);
        dirty.addPoint(from.x() - width, from.y() - width);
        dirty.addPoint(from.x() + width, from.y() + width);
        dirty.addPoint(to.x() - width, to.y() - width);
        dirty.addPoint(to.x() + width, to.y() + width);
        strokes.push_back(std::move(stroke));
    }
    std::vector<const Element*> ptrs;
    Document* doc = session.getDocument();
    doc->lock();
    for (auto&& st: strokes) {
        ptrs.push_back(st.get());
        layer->addElement(std::move(st));
    }
    doc->unlock();
    pageRef->fireElementsChanged(ptrs, dirty);
    auto undo = std::make_unique<GroupUndoAction>();
    for (const Element* e: ptrs) {
        undo->addAction(std::make_unique<InsertUndoAction>(pageRef, layer, e));
    }
    session.getUndoRedoHandler()->addUndoAction(std::move(undo));
    return true;
}

bool CanvasView::copyPdfText() {
    if (!hasPdfTextSelection()) {
        return false;
    }
    QGuiApplication::clipboard()->setText(QString::fromStdString(selectedPdfText()));
    return true;
}

CanvasView::NavPoint CanvasView::currentPlace() const {
    const double zoom = viewController.zoom();
    const QPointF topLeft = viewController.visibleContentRect().topLeft();
    const QSizeF size = viewController.viewSize();
    const size_t idx = layout.nearestPage(topLeft + QPointF(size.width() / 2, size.height() / 2), zoom);
    if (idx >= pages.size()) {
        return {};
    }
    return {pages[idx]->getPage(), (topLeft - layout.pageRect(idx, zoom).topLeft()) / zoom};
}

bool CanvasView::restorePlace(const NavPoint& place) {
    std::optional<size_t> idx;
    for (size_t i = 0; i < pages.size(); ++i) {
        if (pages[i]->getPage() == place.page) {
            idx = i;
        }
    }
    if (!idx) {
        return false;  // the page was deleted
    }
    const double zoom = viewController.zoom();
    viewController.setScrollPosition(layout.pageRect(*idx, zoom).topLeft() + place.offset * zoom);
    updateVisibility();  // a jump: the most visible page becomes the current one right away
    return true;
}

void CanvasView::jumpToPage(size_t page) {
    if (page >= pages.size()) {
        return;
    }
    rememberPlaceBefore(page);
    setCurrentPageNo(page);  // (the session's page for the tab's view, else the view's own)
    viewController.scrollToPage(page);
}

void CanvasView::jumpToRect(size_t page, QRectF rect) {
    if (page >= pages.size()) {
        return;
    }
    const QRectF p = layout.pageRect(page, viewController.zoom());
    const QPointF there = p.topLeft() + rect.topLeft() * viewController.zoom();
    if (const NavPoint here = currentPlace(); here.page && !viewController.visibleContentRect().contains(there)) {
        pushPlace(here);  // (also from another place of the same page: a text on one continuous page)
    }
    setCurrentPageNo(page);
    viewController.scrollToPageRect(page, rect.adjusted(-20, -40, 20, 40));
}

void CanvasView::showPlace(size_t page, const QRectF& rect) {
    if (page >= pages.size()) {
        return;
    }
    setCurrentPageNo(page);
    viewController.scrollToPage(page);
    if (!rect.isEmpty()) {
        viewController.scrollToPageRect(page, rect.adjusted(-20, -40, 20, 40));
    }
}

void CanvasView::markPlace(size_t page, const QRectF& rect) {
    if (page >= pages.size() || rect.isEmpty()) {
        return;
    }
    shownMark = PlaceMark{pages[page]->getPage(), rect, ++markCount};
    markWaits = 0;
    markTimer.start(PLACE_MARK_MS);
    Q_EMIT updateRequested();
}

void CanvasView::jumpToHeading(size_t page, double top) {
    const double z = viewController.zoom();
    // (a rectangle as high as the view, less its bars: centred, its top is near the view's top)
    const double high = std::max(1.0, (viewController.visibleContentRect().height() - 200) / z);
    jumpToRect(page, QRectF(0, std::max(0.0, top - 16), 1, high));
}

void CanvasView::rememberPlaceBefore(size_t page) {
    const NavPoint here = currentPlace();
    if (here.page && here.page != pages[page]->getPage()) {
        pushPlace(here);
    }
}

void CanvasView::pushPlace(const NavPoint& here) {
    backStack.push_back(here);
    if (backStack.size() > 50) {
        backStack.erase(backStack.begin());
    }
    forwardStack.clear();
    Q_EMIT navigationChanged();
}

// --- a second view of the same document (qt/self-reference) -----------------------------------------------------

bool CanvasView::isPrimary() const { return session.isPrimaryView(this); }

size_t CanvasView::currentPageNo() const {
    if (isPrimary()) {
        return session.getCurrentPageNo();
    }
    return pages.empty() ? 0 : std::min(ownPage, pages.size() - 1);
}

void CanvasView::setCurrentPageNo(size_t page) {
    if (isPrimary()) {
        session.setCurrentPageNo(page);  // (tells the models; currentPageChanged follows)
        return;
    }
    if (page >= pages.size() || page == ownPage) {
        return;
    }
    ownPage = page;
    markdownSelectionOnPage(page);
    Q_EMIT currentPageChanged(page);
}

DocumentSession::ViewScope CanvasView::actingScope(std::optional<size_t> page) {
    return {session, this, page.value_or(currentPageNo())};
}

void CanvasView::swapPlacesWith(CanvasView& other) {
    if (&other == this || &other.session != &session) {
        return;
    }
    const NavPoint mine = currentPlace();
    const NavPoint theirs = other.currentPlace();
    auto go = [](CanvasView& v, const NavPoint& here, const NavPoint& to) {
        if (!to.page) {
            return;
        }
        if (here.page) {
            v.pushPlace(here);
        }
        v.restorePlace(to);
    };
    go(*this, mine, theirs);
    go(other, theirs, mine);
}

bool CanvasView::navigateBack() {
    while (!backStack.empty()) {
        NavPoint target = backStack.back();
        backStack.pop_back();
        const NavPoint here = currentPlace();
        if (restorePlace(target)) {
            forwardStack.push_back(here);
            Q_EMIT navigationChanged();
            return true;
        }
    }
    Q_EMIT navigationChanged();
    return false;
}

bool CanvasView::navigateForward() {
    while (!forwardStack.empty()) {
        NavPoint target = forwardStack.back();
        forwardStack.pop_back();
        const NavPoint here = currentPlace();
        if (restorePlace(target)) {
            backStack.push_back(here);
            Q_EMIT navigationChanged();
            return true;
        }
    }
    Q_EMIT navigationChanged();
    return false;
}

void CanvasView::clearNavigation() {
    backStack.clear();
    forwardStack.clear();
    Q_EMIT navigationChanged();
}

void CanvasView::selectAllOnPage() {
    if (readsTextFile()) {
        // All of its text, not only the page's: its pages are only where the text is broken
        clearPdfTextSelection();
        if (textSelection->selectAll()) {
            Q_EMIT pdfTextSelected(viewController.viewToScreen(textSelection->box()));
        }
        return;
    }
    // Port of Control::selectAllOnPage
    const size_t pageNr = currentPageNo();
    const auto scope = actingScope(pageNr);
    if (pageNr >= pages.size()) {
        return;
    }
    clearSelection();
    Document* doc = session.getDocument();
    doc->lock();
    PageRef page = doc->getPage(pageNr);
    Layer* layer = page->getSelectedLayer();
    auto elements = layer->clearNoFree();
    doc->unlock();
    if (!elements.empty()) {
        InsertionOrder insertionOrder;
        insertionOrder.reserve(elements.size());
        Element::Index n = 0;
        for (auto&& e: elements) {
            insertionOrder.emplace_back(std::move(e), n++);
        }
        auto [sel, rg] = SelectionFactory::createFromFloatingElements(&session, page, layer, pages[pageNr].get(),
                                                                      std::move(insertionOrder));
        page->fireRangeChanged(rg);
        setSelection(sel.release());
    }
}

void CanvasView::startText(CanvasPage& page, double x, double y) {
    // Port of XojPageView::startText
    if (textEditor) {
        if (&textEditor->getPage() == &page && textEditor->contains(x, y)) {
            textEditor->mousePressed(x, y);
            return;
        }
        endTextEditing();
    }
    if (markdownEditor) {
        // (on the text being written, also on its other pages: a check box, or the cursor goes there)
        if (markdownEditor->toggleCheckBox(page, x, y) || markdownEditor->tap(page, x, y)) {
            return;
        }
        endTextEditing();
    }
    const auto idx = indexOf(&page);
    if (!idx || toggleMarkdownCheckBox(page, x, y)) {
        return;
    }
    // Markdown: the page's text and text boxes, written on the page (formatted while typing) or beside it. On a
    // sticky note: the note's one Markdown text (the Markdown session finds the note; qt/docs/features/sticky-notes.md)
    bool onNote = false;
    bool onBox = false;
    bool onText = false;
    {
        std::shared_lock lock(*session.getDocument());
        const PageRef p = page.getPage();
        if (const Layer* note = sticky::openNoteAt(*p, x, y)) {
            onNote = true;
            onBox = md::boxAt(*note, x, y) != nullptr;  // (the note's text: its only Markdown text)
        } else {
            const Layer* mdLayer = md::markdownLayer(p);
            onBox = mdLayer && mdLayer->isVisible() && md::boxAt(*mdLayer, x, y);
        }
        for (const Element* e: p->getSelectedLayer()->getElementsView()) {
            onText = onText || (e->getType() == ELEMENT_TEXT && e->hasBoundingBoxContaining(x, y));
        }
    }
    const bool onPageText = !onNote && markdownBoxAt(page, x, y);
    if (onPageText || onBox || !onText) {  // (an ordinary text there is edited as it is)
        if (markdownInPanel) {
            if (onPageText) {
                Q_EMIT markdownRequested(static_cast<int>(*idx));
            } else {
                Q_EMIT markdownBoxRequested(static_cast<int>(*idx), x, y);
            }
        } else {
            startMarkdown(*idx, onPageText, x, y);
        }
        return;
    }
    TextEditor::NewText how;
    how.markdownSize = markdownTextSize;
    textEditor = std::make_unique<TextEditor>(session, page, x, y, how);
    page.addOverlayView(textEditor->createView());
    Q_EMIT textEditingChanged(true);
}

bool CanvasView::writeNoteText() {
    Layer* note = stickyNotes->selectedLayer();
    CanvasPage* page = stickyNotes->selectedPage();
    const auto look = stickyNotes->selectedLook();
    const auto idx = page ? indexOf(page) : std::nullopt;
    if (!note || !look || look->cover || !idx || session.isReadOnly() || isReadingOnly()) {
        return false;
    }
    stickyNotes->clearSelection();
    const auto origin = sticky::textOrigin(*look);
    // (a point on the note's text: the Markdown session takes the note there, see startText)
    const double x = origin.x + 1;
    const double y = origin.y + 1;
    if (markdownInPanel) {
        Q_EMIT markdownBoxRequested(static_cast<int>(*idx), x, y);
        return true;
    }
    startMarkdown(*idx, false, x, y);
    if (!markdownEditor) {
        return false;
    }
    markdownEditor->setCursorPosition(markdownEditor->text().size());  // (at the end of what is written)
    return true;
}

QRectF CanvasView::noteTextHintBox() const {
    if (!markdownEditor || !markdownEditor->cursorBelowNote()) {
        return {};
    }
    const auto note = markdownEditor->noteRect();
    const auto idx = indexOf(&markdownEditor->getPage());
    if (!note || !idx) {
        return {};
    }
    const double zoom = viewController.zoom();
    const QRectF pageRect = pageViewRect(*idx);
    return QRectF(pageRect.topLeft() + note->topLeft() * zoom, note->size() * zoom);
}

bool CanvasView::markdownBoxAt(CanvasPage& page, double x, double y) const {
    std::shared_lock lock(*session.getDocument());
    const PageRef p = page.getPage();
    const Layer* layer = md::markdownLayer(p);
    if (!layer || !layer->isVisible()) {
        return false;
    }
    const Text* box = PageMargins::pageBox(*layer, p);
    return box && box == md::boxAt(*layer, x, y);
}

bool CanvasView::textMode() const { return session.isTextOnPages() && !isReadingOnly(); }

void CanvasView::showTextSource(bool source) {
    // The place kept: what of the text is at the top of the view, and the cursor
    const std::optional<size_t> cursor =
            markdownEditor ? std::optional<size_t>(markdownEditor->cursorPosition()) : std::nullopt;
    const auto [top, below] = textAtTop();
    MarkdownFile::showSource(session, source);
    showTextAt(top, below);
    if (cursor && textMode() && ensureTextEditor()) {
        markdownEditor->setCursorPosition(*cursor);
    }
}

std::pair<size_t, double> CanvasView::textAtTop() const {
    const double zoom = viewController.zoom();
    const double viewTop = viewController.visibleContentRect().top();
    Document& doc = *session.getDocument();
    std::shared_lock lock(doc);
    std::vector<md::Part> parts;
    TextDocument::flowText(doc, 0, nullptr, &parts);
    // The first line that begins in view (the next page's first one, when this page has none)
    for (size_t i = 0; i < parts.size() && i < pages.size(); ++i) {
        const QRectF rect = layout.pageRect(i, zoom);
        const Text* box = rect.bottom() > viewTop ? TextDocument::pageBoxOf(doc.getPage(i)) : nullptr;
        if (!box) {
            continue;
        }
        const double top = (rect.top() - viewTop) / zoom + box->getTransformation().shift.y;
        const md::Part& part = parts[i];
        for (const md::Item& it: md::cachedLayout(box->getText(), md::styleOf(*box)).items) {
            if (it.kind != md::Item::Kind::Text || it.height <= 0 || top + it.y + it.height / 2 < 0) {
                continue;
            }
            for (const md::SourceMap& m: it.sources) {
                if (m.source != md::NO_SOURCE && m.source >= part.prefix) {
                    return {part.begin + (m.source - part.prefix), top + it.y};
                }
            }
        }
    }
    return {parts.empty() ? 0 : parts.back().end, 0};
}

void CanvasView::showTextAt(size_t offset, double below) {
    PageRef page;
    double y = 0;
    {
        Document& doc = *session.getDocument();
        std::shared_lock lock(doc);
        std::vector<md::Part> parts;
        TextDocument::flowText(doc, 0, nullptr, &parts);
        for (size_t i = 0; i < parts.size() && !page; ++i) {
            const Text* box = TextDocument::pageBoxOf(doc.getPage(i));
            if (!box || (parts[i].end <= offset && i + 1 < parts.size())) {
                continue;
            }
            // (from there on: a mark that is not drawn has no place of its own)
            const size_t from = std::max(offset, parts[i].begin) - parts[i].begin + parts[i].prefix;
            const auto drawn = md::sourceRects(*box, from, box->getText().size());
            if (!drawn.empty() || i + 1 == parts.size()) {
                page = doc.getPage(i);
                y = drawn.empty() ? 0 : drawn.front().y;
            }
        }
    }
    if (page) {
        restorePlace({page, {currentPlace().offset.x(), y - below}});
    }
}

bool CanvasView::readsTextFile() const {
    return session.isEditableText() && !session.isTypst() && (isReadingOnly() || session.keepsSource());
}

void CanvasView::keepTextInView(size_t offset) {
    std::optional<std::pair<size_t, QRectF>> place;
    {
        Document& doc = *session.getDocument();
        std::shared_lock lock(doc);
        std::vector<md::Part> parts;
        TextDocument::flowText(doc, 0, nullptr, &parts);
        for (size_t i = 0; i < parts.size() && !place; ++i) {
            const Text* box = TextDocument::pageBoxOf(doc.getPage(i));
            if (!box || (parts[i].end <= offset && i + 1 < parts.size())) {
                continue;
            }
            const size_t from = std::max(offset, parts[i].begin) - parts[i].begin + parts[i].prefix;
            const auto drawn = md::sourceRects(*box, from, box->getText().size());
            const auto before = drawn.empty() ? md::sourceRects(*box, 0, from) : drawn;  // (at the end of the text)
            if (!before.empty()) {
                const auto& r = drawn.empty() ? before.back() : before.front();
                place.emplace(i, QRectF(r.x, r.y, r.width, r.height));
            }
        }
    }
    if (place && !showsPlace(place->first, place->second)) {
        const PageRef page = session.getDocument()->getPage(place->first);
        const double third = viewController.viewSize().height() / viewController.zoom() / 3;
        restorePlace({page, {currentPlace().offset.x(), place->second.y() - third}});
    }
}

std::optional<size_t> CanvasView::textOffsetAt(size_t page, QPointF at) const {
    Document& doc = *session.getDocument();
    std::shared_lock lock(doc);
    std::vector<md::Part> parts;
    TextDocument::flowText(doc, 0, nullptr, &parts);
    const Text* box = page < parts.size() ? TextDocument::pageBoxOf(doc.getPage(page)) : nullptr;
    if (!box) {
        return std::nullopt;
    }
    const auto& origin = box->getTransformation().shift;
    const double x = at.x() - origin.x, y = at.y() - origin.y;
    // The text drawn nearest to the point, its line first (as MarkdownEditor::hit)
    const md::Layout& drawn = md::shownLayout(*box);
    const md::Item* best = nullptr;
    double nearest = 0;
    for (const md::Item& it: drawn.items) {
        if (it.kind != md::Item::Kind::Text || it.sources.empty()) {
            continue;
        }
        const double dy = std::max({0.0, it.y - y, y - it.y - it.height});
        const double dx = std::max({0.0, it.x - x, x - it.x - it.width});
        if (const double d = dy * 1000 + dx; !best || d < nearest) {
            best = &it;
            nearest = d;
        }
    }
    const md::Part& part = parts[page];
    if (!best) {
        return part.begin;
    }
    int index = 0, trailing = 0;
    pango_layout_xy_to_index(best->layout.get(), static_cast<int>(std::clamp(x - best->x, 0.0, best->width) * PANGO_SCALE),
                             static_cast<int>(std::clamp(y - best->y, 0.0, best->height - 0.01) * PANGO_SCALE), &index,
                             &trailing);
    std::optional<size_t> found;
    for (const md::SourceMap& m: best->sources) {
        if (m.source != md::NO_SOURCE && m.source >= part.prefix && (!found || m.start <= index)) {
            const auto in = static_cast<size_t>(std::clamp(index - m.start, 0, static_cast<int>(m.sourceLength)));
            found = part.begin + (m.source - part.prefix) + in;
        }
    }
    return found ? found : part.begin;
}

void CanvasView::textPress(CanvasPage& page, double x, double y) {
    if (markdownEditor && (markdownEditor->toggleCheckBox(page, x, y) || markdownEditor->tapAnywhere(page, x, y))) {
        return;
    }
    const auto idx = indexOf(&page);
    if (!idx) {
        return;
    }
    if (!markdownEditor && toggleMarkdownCheckBox(page, x, y)) {
        return;
    }
    startMarkdown(*idx, true, x, y);
}

bool CanvasView::typesIntoFlow() const {
    if (session.textFile() || session.isReadOnly() || isReadingOnly()) {
        return false;
    }
    Document& doc = *session.getDocument();
    std::shared_lock lock(doc);
    return TextDocument::isTextDocument(doc);
}

bool CanvasView::ensureTextEditor() {
    if (markdownEditor) {
        return true;
    }
    if (textEditor) {
        return false;  // (a text box is being written)
    }
    const size_t page = std::min(currentPageNo(), session.getDocument()->getPageCount() - 1);
    if (textMode()) {
        startMarkdown(page, true, PageMargins::FULL, PageMargins::FULL);
        return markdownEditor != nullptr;
    }
    if (!typesIntoFlow()) {
        return false;
    }
    // A text document of notes: at the end of what the page in view holds of its text (as the writing button starts
    // it), or at the end of the text when that page is after it
    size_t end = 1;
    double w = 0;
    double h = 0;
    size_t at = page;
    {
        Document& doc = *session.getDocument();
        std::shared_lock lock(doc);
        TextDocument::flowText(doc, 0, &end);
        at = std::min(page, end - 1);
        w = doc.getPage(at)->getWidth();
        h = doc.getPage(at)->getHeight();
    }
    startMarkdown(at, true, w, h);  // (the bottom right: the cursor at the end of the page's part)
    if (markdownEditor && at == end - 1) {
        // The text's last page: at its very end (a space typed last stays before the cursor), before the line
        // breaks that end it
        const std::string& text = markdownEditor->text();
        const size_t last = text.find_last_not_of('\n');
        markdownEditor->setCursorPosition(last == std::string::npos ? 0 : last + 1);
    }
    return markdownEditor != nullptr;
}

void CanvasView::startMarkdown(size_t pageNo, bool pageText, double x, double y) {
    endTextEditing();
    if (textMode()) {
        // A text file: as it was opened (its boxes' style wins where there are boxes)
        markdownEditor = std::make_unique<MarkdownEditor>(*this, session, pageNo, true, x, y,
                                                          MarkdownFile::style(session));
        Q_EMIT textEditingChanged(true);
        Q_EMIT updateRequested();
        return;
    }
    md::Style style;
    // The text tool's font (the family: its name may have a style, e.g. "Sans Bold") and color, the Markdown size
    PangoFontDescription* d = pango_font_description_from_string(session.getSettings()->getFont().getName().c_str());
    if (const char* family = pango_font_description_get_family(d); family && *family) {
        style.family = family;
    }
    pango_font_description_free(d);
    style.size = markdownTextSize;
    // (the text tool's color, also when started otherwise: the sticky note pill's "Text" with a select tool)
    style.color = pageText ? Color(0, 0, 0) : session.getToolHandler()->getTool(TOOL_TEXT).getColor();
    if (!pageText) {
        commentWritingStarts(pageNo, x, y, style);  // (on a comment's card: small and black, and the card grows)
    }
    markdownEditor = std::make_unique<MarkdownEditor>(*this, session, pageNo, pageText, x, y, style);
    Q_EMIT textEditingChanged(true);
    Q_EMIT updateRequested();
}

void CanvasView::setMarkdownText(double size, bool inPanel) {
    markdownTextSize = size;
    markdownInPanel = inPanel;
}

void CanvasView::endTextEditing() {
    if (markdownEditor) {
        Q_EMIT markdownEnds();
    }
    if (markdownEditor) {
        auto editor = std::move(markdownEditor);  // (null while it finishes: finishing may end text editing again)
        cardWritingEnds(*editor);
        editor.reset();  // finishes (one undo step)
        commentWritingEnds();
        Q_EMIT textEditingChanged(false);
        Q_EMIT updateRequested();
        refreshEmojiCompletion();
    }
    if (!textEditor) {
        return;
    }
    CanvasPage& page = textEditor->getPage();
    page.removeOverlayViewsOf(textEditor.get());
    textEditor.reset();  // finishes (undo action)
    Q_EMIT textEditingChanged(false);
    Q_EMIT updateRequested();
    refreshEmojiCompletion();
}

CanvasTextInput* CanvasView::getTextInput() const {
    if (textEditor) {
        return textEditor.get();
    }
    return markdownEditor.get();
}

bool CanvasView::textKeyPressed(const QKeyEvent* e, bool& finish) {
    finish = false;
    CanvasTextInput* editor = getTextInput();
    if (!editor) {
        return false;
    }
    if (completion.keyPressed(e, *editor)) {
        Q_EMIT emojiCompletionChanged();
        refreshEmojiCompletion();
        return true;
    }
    if (MarkdownEditor::asksSuggestions(*e) && completion.ask(*editor)) {
        Q_EMIT emojiCompletionChanged();
        return true;
    }
    const bool taken = editor->keyPressed(e, finish);
    if (taken && finish) {
        endTextEditing();
    }
    refreshEmojiCompletion();
    return taken;
}

void CanvasView::refreshEmojiCompletion() {
    bool changed = completion.update(getTextInput(), linkSource);
    // The function the cursor is in the brackets of. (Asked with every frame: worked out when the cursor is somewhere else.)
    const MarkdownEditor* cell = markdownEditor && markdownEditor->inCell() ? markdownEditor.get() : nullptr;
    size_t now = 0;
    if (cell) {
        const QPointF at = getViewController().scrollPosition();
        const std::hash<double> h;
        now = std::hash<std::string>()(cell->text()) ^ (cell->cursorPosition() * 0x9e3779b97f4a7c15ULL) ^ std::hash<std::string>()(cell->textBeforeCursor()) ^
              (h(at.x()) * 3) ^ (h(at.y()) * 5) ^ (h(getViewController().zoom()) * 7);
    }
    // (the calculator's names may still be coming)
    if (now != signatureOf || (cell && signature.isEmpty() && signatureLooked.hasExpired(500))) {
        signatureOf = now;
        signatureLooked.start();
        QVariantMap next = cell ? cell->signature() : QVariantMap{};
        changed = changed || !signature.isEmpty() || !next.isEmpty();
        signature = std::move(next);
    }
    if (changed) {
        Q_EMIT emojiCompletionChanged();
    }
}

void CanvasView::chooseEmojiCompletion(int index) {
    if (CanvasTextInput* editor = getTextInput()) {
        completion.choose(index, *editor);
        Q_EMIT emojiCompletionChanged();
        refreshEmojiCompletion();
    }
}

bool CanvasView::insertAtTextCursor(const std::string& text) {
    CanvasTextInput* editor = getTextInput();
    if (!editor) {
        return false;
    }
    editor->replaceBeforeCursor(0, text);
    refreshEmojiCompletion();
    return true;
}

bool CanvasView::scrollToTextCursor() {
    CanvasTextInput* editor = getTextInput();
    const auto index = editor ? indexOf(&editor->getPage()) : std::nullopt;
    if (!index) {
        return false;
    }
    viewController.scrollToPageRect(*index, editor->cursorRectOnPage().adjusted(-20, -20, 20, 20));
    return true;
}

double CanvasView::getZoom() const { return viewController.zoom(); }
XournalppCursor* CanvasView::getCursor() const { return session.getCursor(); }
Control* CanvasView::getControl() const { return &session; }

void CanvasView::ensureRectIsVisible(int x, int y, int width, int height) {
    // Like gtk_adjustment_clamp_page on both axes (content pixels).
    const QRectF visible = viewController.visibleContentRect();
    QPointF pos = viewController.scrollPosition();
    if (x - 5 < visible.left()) {
        pos.setX(x - 5);
    } else if (x + width + 10 > visible.right()) {
        pos.setX(x + width + 10 - visible.width());
    }
    if (y - 5 < visible.top()) {
        pos.setY(y - 5);
    } else if (y + height + 10 > visible.bottom()) {
        pos.setY(y + height + 10 - visible.height());
    }
    viewController.setScrollPosition(pos);
}

XojPageView* CanvasView::getPageViewAt(int x, int y) const {
    if (auto idx = layout.pageAt(QPointF(x, y), viewController.zoom())) {
        return pages[*idx].get();
    }
    return nullptr;
}

int CanvasView::getTotalPixelWidth() const {
    return static_cast<int>(layout.contentSize(viewController.zoom()).width());
}
int CanvasView::getTotalPixelHeight() const {
    return static_cast<int>(layout.contentSize(viewController.zoom()).height());
}
xoj::util::Rectangle<double> CanvasView::getVisibleRect() {
    // The part of the pages that is seen. Upstream's layout is never smaller than its window (it centres the pages
    // inside), so its visible part never starts before 0. Ours holds only the pages: where they are narrower (or
    // shorter) than the window, the margins beside them must not count. Otherwise the edge panning of a dragged
    // selection takes the margin for a part of the layout scrolled out of view, and on every tick pushes the
    // selection sideways by the width of the margin.
    const QRectF content(QPointF(0, 0), layout.contentSize(viewController.zoom()));
    const QRectF r = viewController.visibleContentRect().intersected(content);
    return {r.x(), r.y(), r.width(), r.height()};
}
void CanvasView::scrollRelative(double x, double y) {
    viewController.setScrollPosition(viewController.scrollPosition() + QPointF(x, y));
}

void CanvasView::refreshLayout() {
    std::vector<PageRef> refs;
    refs.reserve(pages.size());
    for (const auto& p: pages) {
        refs.push_back(p->getPage());
    }
    layout.update(*session.getDocument(), refs, layoutConfig());
    jumpedPage.reset();  // (pages came or went: another index)
    viewController.layoutChanged();
    Q_EMIT pagesChanged();
}

void CanvasView::setClock(Clock& to) {
    clock = &to;
    viewController.setClock(to);
    visibilityTimer.setClock(to);
    markTimer.setClock(to);
    lastVisibilityMs.reset();
}

void CanvasView::viewChanged() {
    const int EVERY_MS = visibilityDelay;  // (about one frame)
    // A jump (to a page, a fit, a new size) right away; plain scrolling and zooming send more changes than there are
    // frames, and looking at the visible pages tells the models and moves the sidebar along.
    const std::optional<size_t> toPage = viewController.takePageJump();
    const bool jumped = viewController.takeJumped();
    if (toPage) {
        jumpedPage = toPage;
    } else if (!jumped) {
        jumpedPage.reset();  // scrolled or zoomed by hand: the most visible page is the current one again
    }
    const double now = clock->nowMs();
    if (jumped || !lastVisibilityMs || now - *lastVisibilityMs >= EVERY_MS) {
        lastVisibilityMs = now;
        visibilityTimer.stop();
        updateVisibility();
    } else if (!visibilityTimer.isActive()) {
        visibilityTimer.start(EVERY_MS - static_cast<int>(now - *lastVisibilityMs));
    }
}

void CanvasView::updateVisibility() {
    if (pages.empty()) {
        return;
    }
    ++visibilityCount;
    Perf::add(Perf::Visibility);
    const PerfScope measure(Perf::VisibilityTime);
    const auto [first, last] = visiblePages();
    const double zoom = viewController.zoom();
    size_t mostVisible = currentPageNo();
    double bestArea = -1;
    const QRectF visible = viewController.visibleContentRect();
    const auto shownArea = [&](size_t i) {
        const QRectF inter = layout.pageRect(i, zoom).intersected(visible);
        return inter.width() * inter.height();
    };
    // After a jump to a page, that page is the current one while it can be seen: at the end of the document the
    // page before a small last page may show more of itself.
    if (const auto p = jumpedPage; p && *p >= first && *p <= last && *p < pages.size() && shownArea(*p) > 0) {
        mostVisible = *p;
        bestArea = std::numeric_limits<double>::infinity();
    }
    for (size_t i = first; i <= last && i < pages.size(); ++i) {
        if (const double area = shownArea(i); area > bestArea) {
            bestArea = area;
            mostVisible = i;
        }
    }
    // Render visible pages that have no buffer or a buffer at another zoom/resolution (the render service defers
    // this while a zoom gesture is running), the one the reader looks at first.
    auto render = [&](size_t i) {
        CanvasPage* page = pages[i].get();
        // (a big page drawn in part: again when the part in view leaves what is drawn, PageRaster::setView)
        if (const auto info = page->bufferInfo();
            !info.valid || info.zoom != zoom || info.dpiScale != dpr || !info.whole) {
            page->getRaster().setView(viewOnPage(i));
            if (page->getRaster().ensureRendered(false) && Perf::on()) {
                sharpWanted[page] = QDateTime::currentMSecsSinceEpoch();  // (the last request counts)
            }
        }
    };
    if (mostVisible >= first && mostVisible <= last && mostVisible < pages.size()) {
        render(mostVisible);
    }
    for (size_t i = first; i <= last && i < pages.size(); ++i) {
        if (i != mostVisible) {
            render(i);
        }
    }
    // Upstream Layout::updateVisibility: the most visible page becomes the current one (this tells the models, and
    // the page sidebar follows).
    {
        const PerfScope measure(Perf::CurrentPageTime);
        setCurrentPageNo(mostVisible);
    }
    if (shown) {
        CanvasMemory::instance().used(this);  // (plans what to keep and render in advance once this pauses)
    }
}

// --- memory ----------------------------------------------------------------------------------------------------------

void CanvasView::setReadingOnly(bool on) {
    if (on == readingOnly) {
        return;
    }
    if (readsTextFile()) {
        textFileChanged();  // (what is selected to copy it: the text is written again)
    }
    readingOnly = on;
    if (on) {
        endTextEditing();  // (a text being typed when the document became the reference: kept, as when it is left)
    }
}

bool CanvasView::edgeTap(QPointF viewPos) {
    const double width = viewController.viewSize().width();
    if (!readingOnly || replaying || edgeTapWidth <= 0 || width <= 0) {
        return false;
    }
    const double w = std::min(edgeTapWidth, width / 2);
    const int side = viewPos.x() < w ? -1 : viewPos.x() > width - w ? 1 : 0;
    if (side == 0) {
        return false;
    }
    Q_EMIT edgeTapped(side);
    return true;
}

void CanvasView::middleTap(QPointF viewPos, int count) {
    if (readingOnly && !replaying && edgeTapWidth > 0) {
        Q_EMIT middleTapped(viewPos, count);
    }
}

// --- the replay of the timeline -------------------------------------------------------------------------------------

void CanvasView::rerenderDrawnPages() {
    for (auto& p: pages) {
        if (p->bufferInfo().valid) {
            p->rerenderPage();  // (pages without a picture are drawn so when they come into view)
        }
        p->repaintPage();
    }
    Q_EMIT updateRequested();
}

void CanvasView::startReplay(std::shared_ptr<const timeline::Timeline> timeline, int64_t at) {
    endTextEditing();
    clearSelection();
    auto replay = std::make_shared<TimelineReplay>(*this, std::move(timeline), at);
    {
        std::lock_guard lock(replayMutex);
        replayState = std::move(replay);
    }
    replaying = true;
    rerenderDrawnPages();
}

void CanvasView::seekReplay(int64_t t) {
    if (replayState) {
        replayState->seek(t);
    }
}

void CanvasView::settleReplay() {
    if (replayState) {
        replayState->settle();
    }
}

void CanvasView::endReplay() {
    if (!replayState) {
        return;
    }
    {
        std::lock_guard lock(replayMutex);
        replayState.reset();  // (a render still drawing with its filter keeps it until it is done)
    }
    replaying = false;
    rerenderDrawnPages();
}

std::shared_ptr<const render::ElementFilter> CanvasView::rasterFilter() const {
    std::shared_ptr<TimelineReplay> replay;
    {
        std::lock_guard lock(replayMutex);
        replay = replayState;
    }
    return replay ? replay->rasterFilter() : nullptr;
}

std::optional<int64_t> CanvasView::replayTimeAt(QPointF viewPos) const {
    if (!replayState) {
        return std::nullopt;
    }
    const auto index = layout.pageAt(viewController.viewToContent(viewPos), viewController.zoom());
    if (!index) {
        return std::nullopt;
    }
    const QRectF r = pageViewRect(*index);
    const double zoom = viewController.zoom();
    // (a finger's or a pen's width around the point, as upstream's play tool: 15 points, at least 12 pixels)
    const double radius = std::max(15.0, 12.0 / zoom);
    const auto hit = replayState->shownAt(*index, (viewPos.x() - r.x()) / zoom, (viewPos.y() - r.y()) / zoom, radius);
    if (!hit) {
        return std::nullopt;
    }
    return replayState->timeline().events()[*hit].at;
}

bool CanvasView::rotationAllowed() const {
    if (!rotatable || presenting || session.textFile() || session.isEditableText()) {
        return false;
    }
    Document& doc = *session.getDocument();
    std::shared_lock lock(doc);
    return !TextDocument::isTextDocument(doc);
}

void CanvasView::setRotatable(bool on) {
    rotatable = on;
    if (!on) {
        resetRotation();
    }
}

bool CanvasView::rotateCanvasBy(double degrees) {
    if (!rotationAllowed()) {
        return false;
    }
    viewController.rotateBy(degrees);
    return true;
}

void CanvasView::resetRotation(std::optional<QPointF> screenAnchor) {
    viewController.setRotation(0, screenAnchor);
}

void CanvasView::setShown(bool value) {
    shown = value;
    if (shown) {
        CanvasMemory::instance().used(this);
    }
}

void CanvasView::pageRendered(const CanvasPage* page) {
    if (trimmed) {
        // (the window of an earlier plan, when it was the current view, does not hold any more: its renders in
        // advance still running when it was trimmed land now, beyond what it was allowed; and so do its visible pages)
        CanvasMemory::instance().replan();
        return;
    }
    const auto [from, to] = window;
    if (from > to) {
        return;  // (no plan yet)
    }
    const auto index = indexOf(page);
    if (!index || (*index >= from && *index <= to)) {
        return;
    }
    if (const auto [first, last] = visiblePages(); *index >= first && *index <= last) {
        return;  // (in view: the next plan counts it)
    }
    CanvasMemory::instance().replan();
}

qint64 CanvasView::bufferBytes() const {
    qint64 sum = 0;
    for (const auto& p: pages) {
        if (const auto info = p->bufferInfo(); info.valid) {
            sum += static_cast<qint64>(info.pixelSize.width()) * info.pixelSize.height() * 4;
        }
    }
    return sum;
}

xoj::util::Rectangle<double> CanvasView::viewOnPage(size_t index) const {
    const double zoom = viewController.zoom();
    const QRectF page = layout.pageRect(index, zoom);
    const QRectF v = viewController.visibleContentRect();
    return {(v.x() - page.x()) / zoom, (v.y() - page.y()) / zoom, v.width() / zoom, v.height() / zoom};
}

qint64 CanvasView::pageBytes(size_t index) const {
    const QRectF r = layout.pageRect(index, viewController.zoom());
    qint64 atZoom = static_cast<qint64>(std::ceil(r.width() * dpr)) * static_cast<qint64>(std::ceil(r.height() * dpr)) * 4;
    if (const QSizeF size = layout.pageSize(index); !PageRaster::drawnWhole(size.width(), size.height(), {viewController.zoom(), dpr})) {
        // A big page drawn in part: the part around the view (PageRaster::placementFor)
        const QSizeF v = viewController.viewSize() * 2 * dpr;
        atZoom = std::min<qint64>(atZoom, std::min(static_cast<qint64>(std::ceil(v.width()) * std::ceil(v.height())),
                                                    static_cast<qint64>(PageRaster::WHOLE_PAGE_PIXELS)) * 4);
    }
    const auto info = pages[index]->bufferInfo();
    return info.valid ? std::max(atZoom, static_cast<qint64>(info.pixelSize.width()) * info.pixelSize.height() * 4)
                      : atZoom;
}

qint64 CanvasView::planCache(qint64 share) {
    trimmed = false;
    const size_t n = pages.size();
    if (n == 0) {
        window = {1, 0};
        return 0;
    }
    auto [first, last] = visiblePages();
    if (first > last || last >= n) {
        first = last = std::min(currentPageNo(), n - 1);
    }
    qint64 planned = 0;
    for (size_t i = first; i <= last; ++i) {
        planned += pageBytes(i);  // (the visible pages always stay)
    }
    // Of the rest: 35 % before, 65 % after; where one side has no more pages, the other gets the rest
    const qint64 rest = std::max<qint64>(0, share - planned);
    qint64 beforeBudget = static_cast<qint64>(static_cast<double>(rest) * CanvasMemory::BEFORE_SHARE);
    qint64 afterBudget = rest - beforeBudget;
    size_t from = first, to = last;
    qint64 before = 0, after = 0;
    auto growAfter = [&] {
        while (to + 1 < n && after + pageBytes(to + 1) <= afterBudget) {
            after += pageBytes(++to);
        }
    };
    auto growBefore = [&] {
        while (from > 0 && before + pageBytes(from - 1) <= beforeBudget) {
            before += pageBytes(--from);
        }
    };
    growAfter();
    growBefore();
    if (to + 1 == n) {
        beforeBudget = rest - after;
        growBefore();
    } else if (from == 0) {
        afterBudget = rest - before;
        growAfter();
    }
    window = {from, to};
    for (size_t i = 0; i < n; ++i) {
        if (i < from || i > to) {
            pages[i]->deleteViewBuffer();
        }
    }
    // The PDF cache: the visible pages (edits re-render parts of them)
    std::unordered_set<size_t> visiblePdf;
    for (size_t i = first; i <= last; ++i) {
        if (pages[i]->getPage()->getBackgroundType().isPdfPage()) {
            visiblePdf.insert(pages[i]->getPage()->getPdfPageNr());
        }
    }
    evictPdfCache(std::move(visiblePdf));

    // In advance: nearest first, the two sides in the proportion of their parts
    renderService.dropQueued(RenderService::Priority::Preload);
    const double zoom = viewController.zoom();
    const auto current = static_cast<std::ptrdiff_t>(currentPageNo());
    size_t a = last + 1;
    auto b = static_cast<std::ptrdiff_t>(first) - 1;
    qint64 doneAfter = 0, doneBefore = 0;
    const auto start = static_cast<std::ptrdiff_t>(from);
    while (a <= to || b >= start) {
        const bool takeAfter =
                b < start || (a <= to && static_cast<double>(doneAfter) * CanvasMemory::BEFORE_SHARE <=
                                                 static_cast<double>(doneBefore) * (1 - CanvasMemory::BEFORE_SHARE));
        const size_t i = takeAfter ? a++ : static_cast<size_t>(b--);
        (takeAfter ? doneAfter : doneBefore) += pageBytes(i);
        const auto info = pages[i]->bufferInfo();
        const bool near = std::abs(static_cast<std::ptrdiff_t>(i) - current) <= CanvasMemory::NEAR_PAGES;
        if (!info.valid || (near && (info.zoom != zoom || info.dpiScale != dpr))) {
            pages[i]->getRaster().setView(viewOnPage(i));  // (a big page: its part nearest to the view)
            pages[i]->getRaster().ensureRendered(true);
        }
    }
    return planned + before + after;
}

void CanvasView::evictPdfCache(std::unordered_set<size_t> keep) {
    QThreadPool::globalInstance()->start([cache = pdfCache, keep = std::move(keep)] { cache->evictAllExcept(keep); });
}

qint64 CanvasView::trimTo(qint64 allowed) {
    trimmed = true;
    evictPdfCache({});
    const auto [first, last] = visiblePages();
    const auto current = static_cast<std::ptrdiff_t>(currentPageNo());
    qint64 held = 0;
    std::vector<std::pair<std::ptrdiff_t, size_t>> farthestFirst;  // distance, page
    for (size_t i = 0; i < pages.size(); ++i) {
        if (const auto info = pages[i]->bufferInfo(); info.valid) {
            held += static_cast<qint64>(info.pixelSize.width()) * info.pixelSize.height() * 4;
            if (!(shown && i >= first && i <= last)) {  // (shown in another window: its visible pages stay)
                farthestFirst.emplace_back(std::abs(static_cast<std::ptrdiff_t>(i) - current), i);
            }
        }
    }
    std::sort(farthestFirst.begin(), farthestFirst.end(), std::greater<>());
    for (const auto& [distance, i]: farthestFirst) {
        if (held <= allowed) {
            break;
        }
        const auto info = pages[i]->bufferInfo();
        held -= static_cast<qint64>(info.pixelSize.width()) * info.pixelSize.height() * 4;
        pages[i]->deleteViewBuffer();
    }
    return held;
}

// --- XournalView ---------------------------------------------------------------------------------------------------

size_t CanvasView::getCurrentPage() const { return currentPageNo(); }

void CanvasView::layerChanged(size_t page) {
    if (page < pages.size()) {
        // Layers came or went (also by undo): the page's own layer stays the selected one, not a sticky note
        sticky::leaveNoteLayer(*session.getDocument(), pages[page]->getPage());
        if (const auto note = sticky::changingNoteArea()) {
            // A sticky note came or went: only where it is drawn changed (not the rest of the page, its PDF)
            pages[page]->rerenderRect(note->x, note->y, note->width, note->height);
        } else {
            pages[page]->rerenderPage();
        }
    }
    stickyNotes->layersChanged();
    mixedSelection->validate();
}

std::shared_ptr<PdfCache> CanvasView::rasterPdfCache(bool background) const {
    if (background) {
        if (auto own = backgroundCache()) {
            return own;
        }
    }
    std::lock_guard lock(pdfCacheMutex);
    return pdfCache;
}

std::shared_ptr<PdfCache> CanvasView::backgroundCache() const {
    // (the first render in advance loads the PDF under the lock: a second background worker waits for it, and so does
    // a replacement of the caches on the UI thread; the pages in view do not)
    std::lock_guard lock(backgroundPdfMutex);
    if (!backgroundPdfLoaded) {
        backgroundPdfLoaded = true;
        fs::path path;
        size_t count = 0;
        {
            Document* doc = session.getDocument();
            std::shared_lock docLock(*doc);
            count = doc->getPdfPageCount();
            if (count > 0) {
                path = doc->getPdfFilepath();
            }
        }
        if (!path.empty()) {
            XojPdfDocument own;
            GError* error = nullptr;
            // (not loadable, e.g. with a password, or changed on disk: the document's own instance)
            if (own.load(path, PdfEncryption::passwordOf(path), &error) && own.getPageCount() == count) {
                backgroundPdfCache = std::make_shared<PdfCache>(own, nullptr);  // (keeps nothing: size 0)
            }
            if (error) {
                g_error_free(error);
            }
        }
    }
    return backgroundPdfCache;
}

XojPdfPageSPtr CanvasView::rasterPendingPdfPage(size_t number) const { return session.pendingPdfPage(number); }

void CanvasView::recreatePdfCache() { replacePdfCache(true); }

void CanvasView::retirePdfCache(std::shared_ptr<PdfCache> cache) {
    if (cache) {
        QThreadPool::globalInstance()->start([cache = std::move(cache)] { cache->evictAllExcept({}); });
    }
}

void CanvasView::replacePdfCache(bool rerender) {
    // The new cache is made before it replaces the old one: a render always finds one. A render may still draw with
    // an old one: it holds it, and the old one goes when that render is done.
    auto fresh = std::make_shared<PdfCache>(session.getDocument()->getPdfDocument(), session.getSettings());
    fresh->setMaxSize(std::min<size_t>(4, static_cast<size_t>(std::max(1, session.getSettings()->getPdfPageCacheSize()))));
    std::shared_ptr<PdfCache> old;
    {
        std::lock_guard lock(pdfCacheMutex);
        old = std::exchange(pdfCache, std::move(fresh));
    }
    retirePdfCache(std::move(old));
    {
        std::lock_guard lock(backgroundPdfMutex);
        retirePdfCache(std::exchange(backgroundPdfCache, nullptr));
        backgroundPdfLoaded = false;
    }
    const size_t before = std::exchange(pdfCachePages, session.getDocument()->getPdfPageCount());
    for (auto& p: pages) {
        // (a page drawn again goes to the queue of the pages in view: all of them there would make the pages the
        // reader waits for wait behind every page of the document)
        const PageRef& page = p->getPage();
        if (rerender || (page->getBackgroundType().isPdfPage() && page->getPdfPageNr() >= before)) {
            p->rerenderPage();
        }
    }
}

// --- RasterHost ------------------------------------------------------------------------------------------------------

Document* CanvasView::rasterDocument() const { return session.getDocument(); }

RasterParams CanvasView::rasterParams() const {
    std::lock_guard lock(renderParamsMutex);
    return renderParams;
}

void CanvasView::rasterUpdated(PageRaster* raster, std::optional<xoj::util::Rectangle<double>> area) {
    for (auto& p: pages) {
        if (&p->getRaster() == raster) {
            p->rasterUpdated(area);
            if (auto it = sharpWanted.find(p.get()); it != sharpWanted.end() && !area) {
                // XQT_PERF: how long a page in view waited for its render at the zoom it is shown at
                if (const auto info = p->bufferInfo(); info.valid && info.zoom == viewController.zoom()) {
                    Perf::took(Perf::SharpTime, (QDateTime::currentMSecsSinceEpoch() - it->second) * 1000);
                    sharpWanted.erase(it);
                }
            }
            return;
        }
    }
}

// --- DocumentListener ----------------------------------------------------------------------------------------------

void CanvasView::documentChanged(DocumentChangeType type) {
    if (type == DOCUMENT_CHANGE_CLEARED || type == DOCUMENT_CHANGE_COMPLETE) {
        recreatePdfCache();
        rebuildPages();
    } else if (type == DOCUMENT_CHANGE_PDF_BOOKMARKS) {
        // Another background PDF was loaded: the caches hold the old one. When pasted PDF pages joined the merged
        // PDF, the pages keep their pictures (their PDF pages are the same, with the same numbers).
        replacePdfCache(!session.pdfKeepsPictures());
    }
}

void CanvasView::pageSizeChanged(size_t page) {
    textFileChanged();
    if (page < pages.size()) {
        // A page in view, or one with a picture, is rendered again; the others when they come into view
        // (updateVisibility), so that a change of many pages at once (space for notes on all of them) does not render
        // every page of the document
        const auto [first, last] = visiblePages();
        if ((page >= first && page <= last) || pages[page]->bufferInfo().valid) {
            pages[page]->rerenderPage(true);
        }
    }
    refreshLayout();
}

void CanvasView::pageChanged(size_t page) {
    if (page < pages.size()) {
        pages[page]->rerenderPage();
    }
}

void CanvasView::pageInserted(size_t page) {
    textFileChanged();
    PageRef ref;
    {
        std::shared_lock lock(*session.getDocument());
        ref = session.getDocument()->getPage(page);
    }
    // A second view stays at the place of its reader (the pages written in beside it come and go)
    const NavPoint here = isPrimary() ? NavPoint{} : currentPlace();
    pages.insert(pages.begin() + static_cast<std::ptrdiff_t>(std::min(page, pages.size())),
                 std::make_unique<CanvasPage>(*this, std::move(ref)));
    if (!isPrimary() && page <= ownPage && pages.size() > 1) {
        ++ownPage;  // (the same page, one on)
    }
    refreshLayout();
    if (here.page) {
        restorePlace(here);
    }
    geometry.pagesChanged();  // a page moved elsewhere comes back as a new one
    curtainLayer.pagesChanged();
}

void CanvasView::pageDeleted(size_t page) {
    textFileChanged();
    const NavPoint here = isPrimary() ? NavPoint{} : currentPlace();
    if (page < pages.size()) {
        stickyNotes->pageGoing(pages[page].get());
        mixedSelection->pageGoing(pages[page].get());
        geometry.pageGoing(pages[page].get());
        curtainLayer.pageGoing(pages[page].get());
        sharpWanted.erase(pages[page].get());
        pages.erase(pages.begin() + static_cast<std::ptrdiff_t>(page));
        if (!isPrimary() && page < ownPage) {
            --ownPage;
        }
    }
    refreshLayout();
    if (here.page) {
        restorePlace(here);  // (not if its page went)
    }
    geometry.pagesChanged();
    curtainLayer.pagesChanged();
}

void CanvasView::pageSelected(size_t pageNo) {
    if (isPrimary()) {  // (the session's page is the primary view's; a second view tells itself)
        markdownSelectionOnPage(pageNo);
    }
}

void CanvasView::markdownSelectionOnPage(size_t pageNo) {
    {
        PageRef current;
        {
            std::shared_lock lock(*session.getDocument());
            if (pageNo < session.getDocument()->getPageCount()) {
                current = session.getDocument()->getPage(pageNo);
            }
        }
        sticky::leaveNoteLayer(*session.getDocument(), current);  // (the pen writes on the page, not on a note)
    }
    // A selection of Markdown texts moved to another page is dropped into that page's Markdown layer (made if
    // needed): it is its selected layer for now.
    if (!selection || !markdownSelection || markdownSelection->selection != selection.get() ||
        markdownSelection->inNotes) {
        return;  // (elements of a sticky note moved there: onto that page's own layer, or a note at the end of the move)
    }
    Document* doc = session.getDocument();
    PageRef page;
    {
        std::shared_lock lock(*doc);
        page = doc->getPage(pageNo);
    }
    if (!page || std::any_of(markdownSelection->pages.begin(), markdownSelection->pages.end(),
                             [&](const auto& p) { return p.page == page; })) {
        return;
    }
    MarkdownSelection::Page entry;
    entry.page = page;
    Layer* layer = nullptr;
    {
        std::shared_lock lock(*doc);
        layer = md::markdownLayer(page);
        entry.before = page->getSelectedLayerId();
    }
    if (!layer) {
        layer = new Layer();
        layer->setName(std::string(xoj::markdown::LAYER_NAME));
        session.getLayerController()->insertLayer(page, layer, 0);  // (locks the document)
        entry.created = layer;
        entry.before = entry.before > 0 ? entry.before + 1 : 0;
    }
    {
        std::unique_lock lock(*doc);
        const auto& layers = page->getLayers();
        page->setSelectedLayerId(static_cast<Layer::Index>(
                std::distance(layers.begin(), std::find(layers.begin(), layers.end(), layer)) + 1));
    }
    markdownSelection->pages.push_back(entry);
}

std::optional<Layer::Index> CanvasView::selectMarkdownLayer(const PageRef& page) {
    std::unique_lock lock(*session.getDocument());
    const Layer* layer = md::markdownLayer(page);
    if (!layer || !layer->isVisible() || page->getSelectedLayer() == layer) {
        return std::nullopt;
    }
    const Layer::Index before = page->getSelectedLayerId();
    const auto& layers = page->getLayers();
    page->setSelectedLayerId(static_cast<Layer::Index>(
            std::distance(layers.begin(), std::find(layers.begin(), layers.end(), layer)) + 1));
    return before;
}

void CanvasView::restoreSelectedLayer(const PageRef& page, Layer::Index layer) {
    {
        std::unique_lock lock(*session.getDocument());
        page->setSelectedLayerId(layer);
    }
    session.getLayerController()->fireRebuildLayerMenu();  // (the layer list shows the selected layer)
}

bool CanvasView::isMarkdownLayer(const PageRef& page, Layer::Index layer) const {
    std::shared_lock lock(*session.getDocument());
    const auto& layers = page->getLayers();
    return layer >= 1 && layer <= layers.size() && md::isMarkdownLayer(*layers[layer - 1]);
}

void CanvasView::markdownSelectionMade(const PageRef& page, Layer::Index before) {
    if (!selection || isMarkdownLayer(page, before)) {
        return;
    }
    markdownSelection = MarkdownSelection{selection.get(), {{page, before, nullptr}}};
}

bool CanvasView::hasAnySelection() const {
    return selection || stickyNotes->hasSelection() || mixedSelection->active();
}

void CanvasView::selectTogether(CanvasPage& page, std::vector<Layer*> notes,
                                std::vector<MixedSelection::Item> items) {
    clearSelection();
    if (notes.empty() && items.empty()) {
        return;
    }
    {
        // xournal-qt: a group with any member selected is selected whole (qt/docs/features/groups.md)
        std::shared_lock lock(*session.getDocument());
        std::vector<Layer*> layers;
        for (const auto& item: items) {
            if (std::find(layers.begin(), layers.end(), item.layer) == layers.end()) {
                layers.push_back(item.layer);
            }
        }
        for (Layer* l: layers) {
            std::vector<Element*> in;
            for (const auto& item: items) {
                if (item.layer == l) {
                    in.push_back(item.element);
                }
            }
            const std::vector<Element*> all = groups::withMembers(*l, in);
            for (size_t i = in.size(); i < all.size(); ++i) {
                items.push_back({l, all[i]});
            }
        }
    }
    if (notes.size() == 1 && items.empty()) {
        stickyNotes->select(page, notes.front());  // (one note: its own selection, with its pill and handle)
        return;
    }
    Layer* layer = items.empty() ? nullptr : items.front().layer;
    if (notes.empty() && std::all_of(items.begin(), items.end(), [&](const auto& i) { return i.layer == layer; })) {
        // Elements of one layer: an ordinary selection of them (it can be resized, recolored ...)
        const PageRef ref = page.getPage();
        InsertionOrderRef refs;
        Layer::Index before = 0;
        {
            std::unique_lock lock(*session.getDocument());
            before = ref->getSelectedLayerId();
            const auto layers = ref->getLayersView();
            const auto at = std::find(layers.begin(), layers.end(), layer);
            if (at == layers.end()) {
                return;
            }
            ref->setSelectedLayerId(static_cast<Layer::Index>(std::distance(layers.begin(), at) + 1));
            for (const auto& item: items) {
                refs.emplace_back(item.element, layer->indexOf(item.element));
            }
        }
        std::sort(refs.begin(), refs.end());
        setSelection(SelectionFactory::createFromElementsOnActiveLayer(&session, ref, &page, refs).release());
        if (md::isMarkdownLayer(*layer)) {
            markdownSelectionMade(ref, before);
        }
        return;
    }
    mixedSelection->set(page, std::move(notes), std::move(items));
    session.getToolHandler()->setSelectionEditTools(false, false, false, false);
    ++selectionRev;
    Q_EMIT selectionChanged(true);
    Q_EMIT updateRequested();
}

std::pair<std::vector<Layer*>, std::vector<MixedSelection::Item>> CanvasView::takeSelected(CanvasPage& page) {
    std::vector<Layer*> notes;
    std::vector<MixedSelection::Item> items;
    if (mixedSelection->active()) {
        mixedSelection->validate();
    }
    if (mixedSelection->active() && mixedSelection->selectedPage() == &page) {
        notes = mixedSelection->notes();
        items = mixedSelection->items();
    } else if (stickyNotes->hasSelection() && stickyNotes->selectedPage() == &page) {
        notes.push_back(stickyNotes->selectedLayer());
    } else if (selection && selection->getView() == &page && !selection->isMoving() &&
               !(markdownSelection && markdownSelection->selection == selection.get() && markdownSelection->inNotes)) {
        // Selected elements of the page: back into their layer first (they are out of it while selected)
        std::vector<Element*> elements;
        for (const Element* e: selection->getElementsView()) {
            elements.push_back(const_cast<Element*>(e));
        }
        clearSelection();
        const PageRef ref = page.getPage();
        std::shared_lock lock(*session.getDocument());
        for (Element* e: elements) {
            for (Layer* l: ref->getLayers()) {
                if (l->indexOf(e) != Element::InvalidIndex) {
                    items.push_back({l, e});
                    break;
                }
            }
        }
    }
    clearSelection();
    return {std::move(notes), std::move(items)};
}

void CanvasView::toggleSelected(CanvasPage& page, Layer* note, Element* element) {
    auto [notes, items] = takeSelected(page);
    if (note) {
        if (const auto at = std::find(notes.begin(), notes.end(), note); at != notes.end()) {
            notes.erase(at);
        } else {
            notes.push_back(note);
        }
    }
    if (element) {
        const auto at = std::find_if(items.begin(), items.end(), [&](const auto& i) { return i.element == element; });
        if (at != items.end()) {
            // xournal-qt: its whole group leaves the selection (qt/docs/features/groups.md)
            const Layer* layer = at->layer;
            const uint32_t group = element->getGroup();
            items.erase(std::remove_if(items.begin(), items.end(),
                                       [&](const auto& i) {
                                           return i.element == element ||
                                                  (group != 0 && i.layer == layer && i.element->getGroup() == group);
                                       }),
                        items.end());
        } else {
            std::shared_lock lock(*session.getDocument());
            for (Layer* l: page.getPage()->getLayers()) {
                if (l->indexOf(element) != Element::InvalidIndex) {
                    items.push_back({l, element});
                    break;
                }
            }
        }
    }
    selectTogether(page, std::move(notes), std::move(items));
}

CanvasPage* CanvasView::selectionPage() const {
    if (mixedSelection->active()) {
        return mixedSelection->selectedPage();
    }
    if (stickyNotes->hasSelection()) {
        return stickyNotes->selectedPage();
    }
    return selection ? static_cast<CanvasPage*>(selection->getView()) : nullptr;
}

int CanvasView::selectedCount() const {
    if (mixedSelection->active()) {
        return static_cast<int>(mixedSelection->notes().size() + mixedSelection->items().size());
    }
    if (stickyNotes->hasSelection()) {
        return 1;
    }
    return selection ? static_cast<int>(selection->getElementsView().size()) : 0;
}

bool CanvasView::offersSelectMore() const {
    const ToolType tt = session.getToolHandler()->getToolType();
    const bool areaTool = tt == TOOL_SELECT_RECT || tt == TOOL_SELECT_REGION || tt == TOOL_SELECT_MULTILAYER_RECT ||
                          tt == TOOL_SELECT_MULTILAYER_REGION;
    return areaTool && !isReadingOnly() && !session.isReadOnly() && !textMode();
}

bool CanvasView::canSelectMore() const {
    if (!offersSelectMore()) {
        return false;
    }
    if (mixedSelection->active() || stickyNotes->hasSelection()) {
        return true;
    }
    // Elements of the page (not inside a note: those stay a selection of their own)
    return selection && !(markdownSelection && markdownSelection->selection == selection.get() &&
                          markdownSelection->inNotes);
}

void CanvasView::setSelectingMore(bool on) {
    on = on && canSelectMore();
    if (on == selectMore) {
        return;
    }
    selectMore = on;
    selectMoreTool = session.getToolHandler()->getToolType();
    Q_EMIT selectMoreChanged();
}

bool CanvasView::movingSelection() const {
    return mixedSelection->dragging() || stickyNotes->moving() ||
           (selection && selectionDrag == CURSOR_SELECTION_MOVE);
}

bool CanvasView::toggleAt(QPointF viewPos) {
    CanvasPage* page = pageAt(viewPos);
    const auto idx = page ? indexOf(page) : std::nullopt;
    if (!idx) {
        return false;
    }
    const QRectF r = pageViewRect(*idx);
    const double zoom = viewController.zoom();
    return toggleAt(*page, (viewPos.x() - r.x()) / zoom, (viewPos.y() - r.y()) / zoom);
}

bool CanvasView::toggleAt(CanvasPage& page, double x, double y) {
    if (selectionPage() != &page) {
        setSelectingMore(false);  // (another page: what is tapped there is selected alone, as a tap selects)
    }
    const ToolType tt = session.getToolHandler()->getToolType();
    const bool multiLayer = tt == TOOL_SELECT_MULTILAYER_RECT || tt == TOOL_SELECT_MULTILAYER_REGION;
    constexpr double RADIUS = 5.;  // (as a tap selects an element: SelectObject)
    const auto nearest = [&](const auto& elements, double& best) {
        const Element* found = nullptr;
        for (const Element* e: elements) {
            if (e->intersectsArea(x - RADIUS, y - RADIUS, 2 * RADIUS, 2 * RADIUS)) {
                if (const double d = e->distanceTo(x, y); d < best || d == 0.0) {
                    best = d;
                    found = e;
                }
            }
        }
        return found;
    };
    // What is there: a selected element (a selection of elements holds them out of their layer), else the topmost
    // layer with a note or an element there (the selected layer, the page's Markdown texts, the layers of what is
    // selected; a multi-layer tool: any layer that is no note)
    Layer* note = nullptr;
    Element* element = nullptr;
    if (selection && selectionPage() == &page) {
        double best = RADIUS;
        element = const_cast<Element*>(nearest(selection->getElementsView(), best));
    }
    if (!element) {
        std::shared_lock lock(*session.getDocument());
        const PageRef ref = page.getPage();
        const Layer* selectedLayer = ref->getSelectedLayer();
        const auto layers = ref->getLayersView();
        for (auto l = layers.rbegin(); l != layers.rend() && !note && !element; ++l) {
            Layer* layer = const_cast<Layer*>(*l);
            if (!layer->isVisible()) {
                continue;
            }
            if (const Stroke* paper = sticky::paperOf(*layer)) {
                const auto box = paper->getBoundingBox();
                if (x >= box.x && x <= box.x + box.width && y >= box.y && y <= box.y + box.height) {
                    note = layer;
                }
                continue;
            }
            const bool holdsSelected =
                    mixedSelection->active() && std::any_of(mixedSelection->items().begin(),
                                                            mixedSelection->items().end(),
                                                            [&](const auto& i) { return i.layer == layer; });
            if (multiLayer || layer == selectedLayer || md::isMarkdownLayer(*layer) || holdsSelected) {
                double best = RADIUS;
                element = const_cast<Element*>(nearest(layer->getElementsView(), best));
            }
        }
    }
    if (!note && !element) {
        return false;  // (empty paper: the selection stays as it is)
    }
    toggleSelected(page, note, element);
    if (!hasAnySelection()) {
        setSelectingMore(false);  // (the last one taken away)
    }
    return true;
}

void CanvasView::noteSelectionMade(const PageRef& page, Layer::Index before, Layer* note) {
    if (!selection) {
        restoreSelectedLayer(page, before);
        return;
    }
    sticky::holdLayer(note, true);  // (the note stays the page's selected layer: the selection is dropped there)
    markdownSelection = MarkdownSelection{selection.get(), {{page, before, nullptr}}, {note}, true};
}

Layer::Index CanvasView::selectNoteLayer(const PageRef& page, const Layer* note) {
    std::unique_lock lock(*session.getDocument());
    const Layer::Index before = page->getSelectedLayerId();
    if (const Layer::Index id = sticky::layerIdOf(*page, note)) {
        page->setSelectedLayerId(id);
    }
    return before;
}

std::optional<CanvasView::NoteTarget> CanvasView::noteTarget(size_t pNr, std::optional<QPointF> pagePoint) const {
    // The selected note (one that can be written on), else the note there (qt/docs/features/sticky-notes.md)
    if (const auto look = stickyNotes->selectedLook(); look && !look->cover) {
        if (const auto idx = stickyNotes->selectedPage() ? indexOf(stickyNotes->selectedPage()) : std::nullopt) {
            return NoteTarget{stickyNotes->selectedLayer(), *idx, *look, true};
        }
    }
    if (!pagePoint) {
        return std::nullopt;
    }
    std::shared_lock lock(*session.getDocument());
    if (pNr >= session.getDocument()->getPageCount()) {
        return std::nullopt;
    }
    const PageRef page = session.getDocument()->getPage(pNr);
    Layer* note = sticky::openNoteAt(*page, pagePoint->x(), pagePoint->y());
    const auto look = note ? sticky::lookOf(*note) : std::nullopt;
    if (!look) {
        return std::nullopt;
    }
    return NoteTarget{note, pNr, *look, false};
}

void CanvasView::selectionDragStarts(CursorSelectionType type) {
    selectionDrag = type;
    if (selection) {
        selectionDragFrom = QPointF(selection->getXOnView(), selection->getYOnView());
        selectionDragPage = selection->getView();
    }
}

void CanvasView::endSelectionDrag() {
    EditSelection* sel = selection.get();
    const CursorSelectionType type = std::exchange(selectionDrag, CURSOR_SELECTION_NONE);
    if (!sel) {
        return;
    }
    // Only a move of elements changes where they are: the note under the middle of the selection takes them, else the
    // page (qt/docs/features/sticky-notes.md, "Selecting in a note"). Never the page's Markdown texts.
    const bool ofMarkdown = markdownSelection && markdownSelection->selection == sel && !markdownSelection->inNotes;
    auto* page = static_cast<CanvasPage*>(sel->getView());
    if (type != CURSOR_SELECTION_MOVE || !sel->isMoving() || ofMarkdown || !page || isReadingOnly() ||
        session.isReadOnly()) {
        sel->mouseUp();
        return;
    }
    const PageRef ref = page->getPage();
    const auto r = sel->getRect();
    Layer* from = nullptr;
    Layer* to = nullptr;
    Layer::Index own = 0;  // the page's own layer (the one selected before a selection in a note)
    {
        std::shared_lock lock(*session.getDocument());
        from = ref->getSelectedLayer();
        to = sticky::openNoteAt(*ref, r.x + r.width / 2, r.y + r.height / 2);
        if (!to && sticky::isNote(*from)) {
            if (markdownSelection && markdownSelection->selection == sel) {
                for (const auto& p: markdownSelection->pages) {
                    if (p.page == ref) {
                        own = p.before;
                    }
                }
            }
            const auto layers = ref->getLayersView();
            if (own == 0 || own > layers.size() || sticky::isNote(*layers[own - 1])) {
                own = 0;
                for (size_t i = layers.size(); i > 0 && own == 0; --i) {
                    if (!sticky::isNote(*layers[i - 1])) {
                        own = static_cast<Layer::Index>(i);
                    }
                }
            }
            to = own ? const_cast<Layer*>(layers[own - 1]) : nullptr;
        }
    }
    if (!to || to == from || r.x + r.width / 2 < 0 || r.y + r.height / 2 < 0 ||
        r.x + r.width / 2 > ref->getWidth() || r.y + r.height / 2 > ref->getHeight()) {
        sel->mouseUp();  // (beside the page: upstream's move puts it back)
        return;
    }
    const bool intoNote = sticky::isNote(*to);
    if (page != selectionDragPage) {
        // Moved onto another page: upstream's move changes the layer too (to that page's selected layer) as one step
        const Layer::Index before = selectNoteLayer(ref, to);
        sel->mouseUp();
        if (intoNote) {
            sticky::holdLayer(to, true);
            if (!markdownSelection || markdownSelection->selection != sel) {
                markdownSelection = MarkdownSelection{sel, {}, {}, true};
            }
            markdownSelection->pages.push_back({ref, before, nullptr});
            markdownSelection->notes.push_back(to);
        }
        return;
    }
    // On the same page: the move of this drag and the change of layer are one undo step (upstream's move keeps the
    // layer on the page)
    const double dx = sel->getXOnView() - selectionDragFrom.x();
    const double dy = sel->getYOnView() - selectionDragFrom.y();
    InsertionOrder order = sel->makeMoveEffective();  // (the elements where they are shown, out of the selection)
    std::vector<Element*> elements;
    std::vector<Element::Index> indices;
    for (const auto& [e, index]: order) {
        elements.push_back(e.get());
        indices.push_back(index);
    }
    clearSelection();  // (it holds nothing any more; the page's layer as before a selection in a note)
    {
        std::unique_lock lock(*session.getDocument());
        for (auto& [e, index]: order) {
            to->addElement(std::move(e));
        }
    }
    const bool outOfNote = sticky::isNote(*from);
    session.getUndoRedoHandler()->addUndoAction(std::make_unique<sticky::ContentMoveUndoAction>(
            ref, elements, from, indices, to, dx, dy,
            QCoreApplication::translate("StickyNotes", !intoNote   ? "Move out of sticky note"
                                                       : outOfNote ? "Move to another sticky note"
                                                                   : "Move into sticky note")
                    .toStdString()));
    // Selected again, in their new layer
    InsertionOrderRef refs;
    Layer::Index before = 0;
    {
        std::unique_lock lock(*session.getDocument());
        for (Element* e: elements) {
            refs.emplace_back(e, to->indexOf(e));
        }
        before = ref->getSelectedLayerId();
        ref->setSelectedLayerId(sticky::layerIdOf(*ref, to));
    }
    std::sort(refs.begin(), refs.end());
    setSelection(SelectionFactory::createFromElementsOnActiveLayer(&session, ref, page, refs).release());
    if (intoNote) {
        noteSelectionMade(ref, before, to);
    }
    page->rerenderPage();
    Q_EMIT updateRequested();
}

void CanvasView::endMarkdownSelection() {
    auto ended = std::move(markdownSelection);
    markdownSelection.reset();
    if (!ended) {
        return;
    }
    for (const Layer* note: ended->notes) {
        sticky::holdLayer(note, false);
    }
    for (const auto& p: ended->pages) {
        Layer::Index before = p.before;
        if (p.created && p.created->getElements().empty()) {  // made for a move that went elsewhere
            session.getLayerController()->removeLayer(p.page, p.created);  // (locks the document)
            delete p.created;
            before = before > 0 ? before - 1 : 0;
        }
        std::unique_lock lock(*session.getDocument());
        p.page->setSelectedLayerId(std::min<Layer::Index>(before, p.page->getLayerCount()));
    }
    session.getLayerController()->fireRebuildLayerMenu();  // (the layer list shows the selected layer)
}

}  // namespace xqt

namespace xqt {

void CanvasView::setPluginPreview(size_t page, std::vector<ElementPtr> elements) {
    preview.page = page;
    preview.elements = std::move(elements);
    ++preview.revision;
    Q_EMIT updateRequested();
}

void CanvasView::clearPluginPreview() {
    if (preview.elements.empty()) {
        return;
    }
    preview.elements.clear();
    ++preview.revision;
    Q_EMIT updateRequested();
}

}  // namespace xqt
