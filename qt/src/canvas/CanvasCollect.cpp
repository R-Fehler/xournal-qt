// xournal-qt: what of a canvas is sent to a collection (qt/docs/features/collections.md): the selected text, a mark, a
// selection of elements. What becomes of it is the window's (app/CollectControl).
#include <mutex>
#include <shared_mutex>

#include "control/ToolHandler.h"
#include "control/tools/EditSelection.h"
#include "control/tools/PdfElemSelection.h"
#include "model/Document.h"
#include "model/Layer.h"
#include "model/Stroke.h"
#include "model/Text.h"
#include "model/XojPage.h"
#include "session/CollectedCard.h"
#include "session/Comments.h"
#include "session/DocumentSession.h"
#include "session/StickyNote.h"

#include "CanvasPage.h"
#include "CanvasView.h"
#include "DrawnTextSelection.h"
#include "MixedSelection.h"
#include "StickyNotes.h"

namespace xqt {

Color CanvasView::highlightColor() const {
    return pdfHighlightColor ? *pdfHighlightColor : session.getToolHandler()->getTool(TOOL_HIGHLIGHTER).getColor();
}

std::optional<CanvasView::Taken> CanvasView::takeSelectedText() {
    if (!hasPdfTextSelection()) {
        return std::nullopt;
    }
    Taken taken;
    taken.what = Taken::What::Text;
    taken.text = QString::fromStdString(selectedPdfText());
    taken.bar = highlightColor();
    if (textSelection->active()) {
        const auto [page, part] = textSelection->firstPart();
        taken.page = page;
        taken.area = part;
        clearPdfTextSelection();
    } else {
        const auto index = pdfSelectionPage ? indexOf(pdfSelectionPage) : std::nullopt;
        if (!index) {
            return std::nullopt;
        }
        taken.page = *index;
        for (const XojPdfRectangle& r: pdfSelection->getSelectedTextRects()) {
            taken.area |= QRectF(QPointF(std::min(r.x1, r.x2), std::min(r.y1, r.y2)),
                                 QPointF(std::max(r.x1, r.x2), std::max(r.y1, r.y2)));
        }
        // (marked where it may be; a document for reading only stays as it is)
        if (commentsAllowed()) {
            endTextEditing();
            markSelectedText(PdfTextMode::Highlight);
        }
        clearPdfTextSelection();
    }
    return taken.text.trimmed().isEmpty() ? std::nullopt : std::optional(taken);
}

std::optional<CanvasView::Taken> CanvasView::takeMark(bool selectedComment) {
    Taken taken;
    taken.what = Taken::What::Mark;
    std::shared_lock lock(*session.getDocument());
    const Document& doc = *session.getDocument();
    if (offeredMark && !selectedComment) {
        const auto [index, at] = *offeredMark;
        if (index >= doc.getPageCount()) {
            return std::nullopt;
        }
        const auto hit = comments::markAt(*doc.getPage(index), at.x(), at.y(), MARK_REACH_PX / viewController.zoom());
        if (!hit) {
            return std::nullopt;
        }
        taken.page = index;
        taken.area = comments::boxOf(hit->strokes);
        taken.bar = hit->strokes.front()->getColor();
        if (hit->card) {
            taken.comment = QString::fromStdString(comments::cardOf(*hit->card)->id);
        }
        return taken;
    }
    // The selected comment: its mark
    const Layer* layer = stickyNotes->selectedLayer();
    const auto index = stickyNotes->selectedPage() ? indexOf(stickyNotes->selectedPage()) : std::nullopt;
    const auto card = layer && index ? comments::cardOf(*layer) : std::nullopt;
    if (!card) {
        return std::nullopt;
    }
    const auto strokes = comments::strokesOf(*doc.getPage(*index), card->id);
    if (strokes.empty()) {
        return std::nullopt;
    }
    taken.page = *index;
    taken.area = comments::boxOf(strokes);
    taken.bar = card->color;
    taken.comment = QString::fromStdString(card->id);
    return taken;
}

std::optional<CanvasView::Taken> CanvasView::takeSelection() {
    Taken taken;
    taken.what = Taken::What::Picture;
    taken.bar = highlightColor();
    std::optional<size_t> index;
    if (const EditSelection* sel = getSelection()) {
        const auto r = sel->getRect();
        taken.area = QRectF(r.x, r.y, r.width, r.height);
        index = indexOf(dynamic_cast<const CanvasPage*>(sel->getView()));
    } else if (mixedSelection->active()) {
        if (const auto r = mixedSelection->bounds()) {
            taken.area = QRectF(r->x, r->y, r->width, r->height);
            index = indexOf(mixedSelection->selectedPage());
        }
    }
    if (!index || taken.area.isEmpty()) {
        return std::nullopt;
    }
    taken.page = *index;
    clearSelection();  // (the elements are on their page again)
    return taken;
}

}  // namespace xqt
