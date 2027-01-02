// xournal-qt: comments on marked text and areas in the canvas (qt/docs/features/comments.md): what a tap on a mark
// offers, a new comment and writing it, resolving and deleting. The model and the undo steps: session/Comments.h.
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <vector>

#include "model/Document.h"
#include "model/Element.h"
#include "model/Stroke.h"
#include "model/Text.h"
#include "model/XojPage.h"
#include "undo/UndoRedoHandler.h"

#include "CanvasPage.h"
#include "CanvasView.h"
#include "MarkdownEditor.h"
#include "StickyNotes.h"
#include "session/CollectedCard.h"
#include "session/SequenceUndoAction.h"

namespace xqt {

namespace {
/// How far beside a thin mark (an underline) a tap still means it (view pixels)
constexpr double MARK_REACH_PX = 6;

/// Nothing is written on a card yet: only its paper, or an emptied text
bool nothingOn(const Layer& card) {
    const Stroke* paper = sticky::paperOf(card);
    for (const Element* e: card.getElementsView()) {
        if (e == paper) {
            continue;
        }
        if (e->getType() != ELEMENT_TEXT ||
            static_cast<const Text*>(e)->getText().find_first_not_of(" \t\r\n") != std::string::npos) {
            return false;
        }
    }
    return true;
}

/// Space at a page's side comes or goes: the slide stays where it is on the screen
class KeepSlide {
public:
    explicit KeepSlide(CanvasView& view): view(view), page(view.currentPageNo()), before(place()) {}
    ~KeepSlide() {
        if (const auto now = place(); before && now && *now != *before) {
            view.getViewController().panBy(*before - *now);
        }
    }
    KeepSlide(const KeepSlide&) = delete;
    KeepSlide& operator=(const KeepSlide&) = delete;

private:
    std::optional<QPointF> place() const {
        Document& doc = *view.getSession().getDocument();
        std::shared_lock lock(doc);
        if (page >= doc.getPageCount() || page >= view.pageCount()) {
            return std::nullopt;
        }
        const auto& s = doc.getPage(page)->getNoteSpace();
        return view.pageViewRect(page).topLeft() + QPointF(s.left, s.top) * view.getViewController().zoom();
    }
    CanvasView& view;
    size_t page;
    std::optional<QPointF> before;
};
}  // namespace

std::optional<std::pair<size_t, QPointF>> CanvasView::pagePointAt(QPointF viewPos) const {
    const auto index = layout.pageAt(viewController.viewToContent(viewPos), viewController.zoom());
    if (!index) {
        return std::nullopt;
    }
    return std::pair(*index, (viewPos - pageViewRect(*index).topLeft()) / viewController.zoom());
}

bool CanvasView::commentsAllowed() const {
    return !isReadingOnly() && !session.isReadOnly() && !textMode() && !session.isTypst() && !replay();
}

CanvasView::MarkHit CanvasView::markAt(QPointF viewPos) {
    offeredMark = commentsAllowed() ? pagePointAt(viewPos) : std::nullopt;
    if (!offeredMark) {
        return MarkHit::None;
    }
    const auto& [index, at] = *offeredMark;
    std::shared_lock lock(*session.getDocument());
    const auto hit = comments::markAt(*session.getDocument()->getPage(index), at.x(), at.y(),
                                      MARK_REACH_PX / viewController.zoom());
    if (!hit) {
        offeredMark.reset();
        return MarkHit::None;
    }
    return hit->card ? MarkHit::Commented : MarkHit::Mark;
}

bool CanvasView::offerComment(QPointF viewPos) {
    if (!commentsAllowed()) {
        return false;
    }
    if (const auto at = pagePointAt(viewPos)) {
        // A comment's card: it is selected (its actions beside it)
        Layer* card = nullptr;
        {
            std::shared_lock lock(*session.getDocument());
            card = sticky::noteAt(*session.getDocument()->getPage(at->first), at->second.x(), at->second.y());
            card = card && comments::isCard(*card) ? card : nullptr;
        }
        if (card) {
            stickyNotes->select(*getPage(at->first), card);
            return true;
        }
    }
    switch (markAt(viewPos)) {
        case MarkHit::None:
            return false;
        case MarkHit::Commented:
            return commentOnMark(false);
        case MarkHit::Mark:
            break;
    }
    Q_EMIT commentOffered(viewController.viewToScreen(viewPos));
    return true;
}

bool CanvasView::commentOnMark(bool write) {
    if (!offeredMark || !commentsAllowed()) {
        return false;
    }
    const auto [index, at] = *std::exchange(offeredMark, std::nullopt);
    std::optional<comments::Hit> hit;
    {
        std::shared_lock lock(*session.getDocument());
        if (index < session.getDocument()->getPageCount()) {
            hit = comments::markAt(*session.getDocument()->getPage(index), at.x(), at.y(),
                                   MARK_REACH_PX / viewController.zoom());
        }
    }
    if (!hit) {
        return false;
    }
    if (hit->card) {
        clearPdfTextSelection();
        stickyNotes->select(*getPage(index), hit->card);
        return !write || writeNoteText();
    }
    return newComment(index, hit->strokes, false);
}

bool CanvasView::commentSelectedText() {
    if (!commentsAllowed() || !hasPdfTextSelection() || !pdfSelectionPage) {
        return false;
    }
    const auto index = indexOf(pdfSelectionPage);
    if (!index) {
        return false;
    }
    endTextEditing();
    // The mark and its comment: one step
    UndoGathering gathering(session, tr("Add comment").toStdString());
    const std::vector<Stroke*> strokes = markSelectedText(PdfTextMode::Highlight);
    if (strokes.empty() || !newComment(*index, strokes, true, &gathering)) {
        return false;
    }
    return true;
}

bool CanvasView::newComment(size_t index, const std::vector<Stroke*>& mark, bool own, UndoGathering* gathering) {
    endTextEditing();
    clearPdfTextSelection();
    clearSelection();
    pressOnComment = false;
    Layer* card = nullptr;
    {
        KeepSlide keep(*this);
        card = comments::create(session, index, mark, own);
    }
    if (!card) {
        return false;
    }
    if (gathering) {
        gathering->commit();
    }
    Q_EMIT notesChanged();
    const PageRef page = getPage(index)->getPage();
    writtenComment = WrittenComment{page, card, comments::NEW_HEIGHT, true,
                                    session.getUndoRedoHandler()->undoDescription()};
    const auto look = sticky::lookOf(*card);
    startMarkdown(index, false, sticky::textOrigin(*look).x + 1, sticky::textOrigin(*look).y + 1);
    viewController.scrollToPageRect(index, QRectF(look->rect.x, look->rect.y, look->rect.width, look->rect.height));
    return true;
}

// --- writing on a card ---------------------------------------------------------------------------------------------

void CanvasView::commentWritingStarts(size_t index, double x, double y, md::Style& style) {
    std::shared_lock lock(*session.getDocument());
    const PageRef page = session.getDocument()->getPage(index);
    Layer* note = sticky::openNoteAt(*page, x, y);
    if (note && collected::isCard(*note)) {
        const auto rect = sticky::lookOf(*note)->rect;
        writtenCard = WrittenCard{page, note, rect.height,
                                  rect.height <= collected::heightFor(*note, rect.width) + 1};
        return;
    }
    if (!note || !comments::isCard(*note)) {
        return;
    }
    style.size = std::min(style.size, comments::TEXT_SIZE);
    style.color = Color(0, 0, 0);
    if (!writtenComment || writtenComment->card != note) {
        writtenComment = WrittenComment{page, note, sticky::lookOf(*note)->rect.height, false, {}};
    }
}

double CanvasView::normalMarkdownSize() const {
    return writtenComment ? std::min(markdownTextSize, comments::TEXT_SIZE) : markdownTextSize;
}

bool CanvasView::growComment(double bottom) {
    if (writtenCard) {
        return collected::grow(session, writtenCard->page, *writtenCard->card, bottom);
    }
    return writtenComment && comments::grow(session, writtenComment->page, *writtenComment->card, bottom);
}

void CanvasView::cardWritingEnds(MarkdownEditor& editor) {
    if (!writtenCard) {
        return;
    }
    const WrittenCard done = *std::exchange(writtenCard, std::nullopt);
    {
        std::shared_lock lock(*session.getDocument());
        if (sticky::layerIdOf(*done.page, done.card) == 0) {
            return;  // (undone meanwhile)
        }
    }
    // (the text and the card's new height are one step)
    if (auto step = collected::fit(session, done.page, *done.card, done.height, done.tight)) {
        editor.addToStep(std::move(step));
    }
}

void CanvasView::commentWritingEnds() {
    if (!writtenComment) {
        return;
    }
    bool empty = false;
    {
        std::shared_lock lock(*session.getDocument());
        if (sticky::layerIdOf(*writtenComment->page, writtenComment->card) == 0) {
            writtenComment.reset();  // (undone meanwhile)
            return;
        }
        empty = nothingOn(*writtenComment->card);
    }
    if (!empty) {
        const WrittenComment done = *std::exchange(writtenComment, std::nullopt);
        comments::fit(session, done.page, *done.card, done.height, done.fresh);
    } else if (!pressOnComment) {
        dropEmptyComment();
    }
}

void CanvasView::dropEmptyComment() {
    if (!writtenComment || markdownEditor) {
        return;
    }
    const WrittenComment w = *std::exchange(writtenComment, std::nullopt);
    std::string id;
    {
        std::shared_lock lock(*session.getDocument());
        if (sticky::layerIdOf(*w.page, w.card) == 0 || !nothingOn(*w.card)) {
            return;  // (undone, or the pen wrote on it)
        }
        id = comments::cardOf(*w.card)->id;
    }
    if (stickyNotes->selectedLayer() == w.card) {
        stickyNotes->clearSelection();
    }
    KeepSlide keep(*this);
    UndoRedoHandler* undo = session.getUndoRedoHandler();
    if (w.fresh && undo->undoDescription() == w.step) {
        undo->undo();  // (nothing came of it: as if it had not been begun)
        Q_EMIT notesChanged();
        return;
    }
    size_t index = 0;
    {
        std::shared_lock lock(*session.getDocument());
        index = session.getDocument()->indexOf(w.page);
    }
    comments::remove(session, {{index, id}});
    Q_EMIT notesChanged();
}

void CanvasView::pressBegins(QPointF viewPos) {
    pressOnComment = false;
    if (!writtenComment) {
        return;
    }
    if (const auto at = pagePointAt(viewPos)) {
        std::shared_lock lock(*session.getDocument());
        pressOnComment = session.getDocument()->getPage(at->first) == writtenComment->page &&
                         sticky::noteAt(*writtenComment->page, at->second.x(), at->second.y()) == writtenComment->card;
    }
    if (!pressOnComment) {
        dropEmptyComment();
    }
}

// --- resolved and deleted ------------------------------------------------------------------------------------------

std::optional<comments::Ref> CanvasView::selectedComment() const {
    const Layer* layer = stickyNotes->selectedLayer();
    const auto index = stickyNotes->selectedPage() ? indexOf(stickyNotes->selectedPage()) : std::nullopt;
    if (!layer || !index) {
        return std::nullopt;
    }
    std::shared_lock lock(*session.getDocument());
    const auto card = comments::cardOf(*layer);
    return card ? std::optional(comments::Ref{*index, card->id}) : std::nullopt;
}

size_t CanvasView::changeComments(const std::vector<comments::Ref>& refs, CommentChange change) {
    if (!commentsAllowed()) {
        return 0;
    }
    endTextEditing();
    clearSelection();
    KeepSlide keep(*this);
    const size_t n = change == CommentChange::Delete ? comments::remove(session, refs)
                                                     : comments::resolve(session, refs, change == CommentChange::Resolve);
    if (n > 0) {
        Q_EMIT notesChanged();
    }
    return n;
}

}  // namespace xqt
