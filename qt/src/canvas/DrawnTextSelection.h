/*
 * xournal-qt: selected text of a Markdown or text file while it is read only (qt/docs/features/zen.md, "Selecting text
 * with the mouse").
 *
 * The text is selected as it is drawn (MdSelect.h), from a place on one page to a place on another. It is the
 * counterpart of upstream's PdfElemSelection: CanvasView's functions for selected PDF text (selectPdfTextAt,
 * dragPdfSelection, copyPdfText, ...) work on it in a text file, so the mouse, a long press, the knobs and the
 * actions beside the text are the same as on a PDF page.
 *
 * It is dropped as soon as the text or its pages change.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <QPointF>
#include <QRectF>

#include "model/OverlayBase.h"

#include "MdSelect.h"

class Text;

namespace xqt {

class CanvasPage;
class CanvasView;

class DrawnTextSelection final: public OverlayBase {
public:
    explicit DrawnTextSelection(CanvasView& view): view(view) {}

    /// All places are view coordinates.
    bool active() const { return range.has_value(); }
    /// The word there, or its whole line. False (and nothing selected) when there is no text.
    bool selectAt(QPointF at, bool wholeLine);
    /// From one place to another, on any pages: each is the place in the text nearest to it. False (and nothing
    /// selected) when there is nothing between them.
    bool selectBetween(QPointF from, QPointF to);
    /// The whole text of the file.
    bool selectAll();
    /// One end goes to another place, the other one stays. It stops at the other one (false: nothing changed).
    bool drag(QPointF to, bool startEnd);
    /// Nothing selected any more. True if there was something.
    bool clear();

    /// Where the selection begins (top left) and ends (bottom right), for the knobs
    QRectF ends() const;
    /// A box around it (the pages between the first and the last one: the whole page)
    QRectF box() const;
    bool contains(QPointF at) const;
    /// The first page of it, and where it is there (page coordinates)
    std::pair<size_t, QRectF> firstPart() const;
    std::string text() const;

    /// Its part of a page (page coordinates): a rectangle per line
    const std::vector<QRectF>& rectsOn(size_t page) const;

private:
    struct Place {
        size_t page = 0;
        md::TextPlace at;
        auto operator<=>(const Place&) const = default;
    };
    using Range = std::pair<Place, Place>;

    std::optional<Place> placeAt(QPointF at) const;
    /// Select this (nothing: clear); the pages it was on and is on are drawn again.
    bool set(std::optional<Range> to);
    /// The part of the selection on a page (it has one)
    std::optional<md::TextRange> rangeOn(size_t page, const Text& text) const;

    CanvasView& view;
    std::optional<Range> range;
    mutable std::map<size_t, std::vector<QRectF>> rects;  ///< rectsOn(), worked out when asked for
};

}  // namespace xqt
