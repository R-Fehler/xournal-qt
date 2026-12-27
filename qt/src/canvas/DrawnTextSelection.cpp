#include "DrawnTextSelection.h"

#include <algorithm>
#include <memory>
#include <shared_mutex>

#include <cairo.h>

#include "control/settings/Settings.h"
#include "model/Document.h"
#include "model/Text.h"
#include "model/XojPage.h"
#include "session/DocumentSession.h"
#include "util/Color.h"
#include "util/Range.h"
#include "view/overlays/OverlayView.h"
#include "view/overlays/PdfElementSelectionView.h"

#include "CanvasPage.h"
#include "CanvasView.h"
#include "MdBox.h"

namespace xqt {

namespace {

/// The selected text of one page, drawn as selected PDF text is
class SelectedTextView final: public xoj::view::OverlayView {
public:
    SelectedTextView(CanvasPage* page, size_t index, const DrawnTextSelection& selection, Color color):
            OverlayView(page), index(index), selection(selection), color(color) {}
    void draw(cairo_t* cr) const override {
        cairo_save(cr);
        for (const QRectF& r: selection.rectsOn(index)) {
            cairo_rectangle(cr, r.x(), r.y(), r.width(), r.height());
        }
        Util::cairo_set_source_rgbi(cr, color, xoj::view::PdfElementSelectionView::SELECTION_OPACITY);
        cairo_fill(cr);
        cairo_restore(cr);
    }
    bool isViewOf(const OverlayBase* overlay) const override { return overlay == &selection; }

private:
    size_t index;
    const DrawnTextSelection& selection;
    Color color;
};

/// The text of a page of a text file (its one Markdown box). Under the document's lock.
const Text* textOf(const CanvasPage& page) {
    const auto boxes = md::boxesOf(*page.getPage());
    return boxes.empty() ? nullptr : boxes.front();
}

QRectF around(const std::vector<QRectF>& rects) {
    QRectF box;
    for (const QRectF& r: rects) {
        box |= r;
    }
    return box;
}

QRectF onView(const CanvasView& view, size_t page, const QRectF& r) {
    const double zoom = view.getViewController().zoom();
    return QRectF(view.pageViewRect(page).topLeft() + r.topLeft() * zoom, r.size() * zoom);
}

QPointF onPage(const CanvasView& view, size_t page, QPointF at) {
    return (at - view.pageViewRect(page).topLeft()) / view.getViewController().zoom();
}

}  // namespace

std::optional<DrawnTextSelection::Place> DrawnTextSelection::placeAt(QPointF at) const {
    if (view.pageCount() == 0) {
        return std::nullopt;
    }
    const size_t page = view.nearestPage(at);
    const QPointF p = onPage(view, page, at);
    std::shared_lock lock(*view.getSession().getDocument());
    const Text* text = textOf(*view.getPage(page));
    const auto place = text ? md::placeNear(*text, p.x(), p.y()) : std::nullopt;
    return place ? std::optional(Place{page, *place}) : std::nullopt;
}

bool DrawnTextSelection::selectAt(QPointF at, bool wholeLine) {
    std::optional<Range> word;
    if (CanvasPage* page = view.pageAt(at)) {
        const size_t index = *view.indexOf(page);
        const QPointF p = onPage(view, index, at);
        std::shared_lock lock(*view.getSession().getDocument());
        if (const Text* text = textOf(*page)) {
            if (const auto found = md::wordAt(*text, p.x(), p.y(), wholeLine)) {
                word = Range{{index, found->first}, {index, found->second}};
            }
        }
    }
    return set(word);
}

bool DrawnTextSelection::selectBetween(QPointF from, QPointF to) {
    const auto a = placeAt(from);
    const auto b = placeAt(to);
    return set(a && b ? std::optional(Range{std::min(*a, *b), std::max(*a, *b)}) : std::nullopt);
}

bool DrawnTextSelection::selectAll() {
    std::optional<Range> all;
    {
        std::shared_lock lock(*view.getSession().getDocument());
        const size_t pages = view.pageCount();
        const auto of = [this](size_t i) {
            const Text* text = textOf(*view.getPage(i));
            return text ? md::allOf(*text) : std::nullopt;
        };
        // (only the first and the last page with text: the others are laid out when they are seen or copied)
        for (size_t i = 0; i < pages && !all; ++i) {
            if (const auto t = of(i)) {
                all = Range{{i, t->first}, {i, t->second}};
            }
        }
        for (size_t i = pages; all && i-- > all->first.page;) {
            if (const auto t = of(i)) {
                all->second = {i, t->second};
                break;
            }
        }
    }
    return set(all);
}

bool DrawnTextSelection::drag(QPointF to, bool startEnd) {
    if (!range) {
        return false;
    }
    // The knob is at the top (or bottom) edge of its line: the place is the middle of a line there
    const auto& lines = rectsOn(startEnd ? range->first.page : range->second.page);
    if (!lines.empty()) {
        const double half = (startEnd ? lines.front() : lines.back()).height() / 2 * view.getViewController().zoom();
        to.ry() += startEnd ? half : -half;
    }
    const auto place = placeAt(to);
    if (!place || (startEnd ? *place >= range->second : *place <= range->first)) {
        return false;
    }
    return set(startEnd ? Range{*place, range->second} : Range{range->first, *place});
}

bool DrawnTextSelection::clear() {
    const bool was = range.has_value();
    set(std::nullopt);
    return was;
}

bool DrawnTextSelection::set(std::optional<Range> to) {
    if (to && to->first == to->second) {
        to.reset();
    }
    if (to == range) {
        return range.has_value();
    }
    const auto on = [](const std::optional<Range>& r, size_t i) {
        return r && i >= r->first.page && i <= r->second.page;
    };
    const std::optional<Range> before = std::exchange(range, to);
    rects.clear();
    for (size_t i = 0; i < view.pageCount(); ++i) {
        CanvasPage* page = view.getPage(i);
        if (on(range, i) && !on(before, i)) {
            page->addOverlayView(std::make_unique<SelectedTextView>(
                    page, i, *this, view.getSession().getSettings()->getSelectionColor()));
        } else if (!on(range, i) && on(before, i)) {
            page->removeOverlayViewsOf(this);
        } else if (on(range, i)) {
            page->flagDirtyRegion(::Range(0, 0, page->getWidth(), page->getHeight()));
        }
    }
    return range.has_value();
}

std::optional<md::TextRange> DrawnTextSelection::rangeOn(size_t page, const Text& text) const {
    if (!range || page < range->first.page || page > range->second.page) {
        return std::nullopt;
    }
    auto part = md::allOf(text);
    if (part && page == range->first.page) {
        part->first = range->first.at;
    }
    if (part && page == range->second.page) {
        part->second = range->second.at;
    }
    return part && part->first < part->second ? part : std::nullopt;
}

const std::vector<QRectF>& DrawnTextSelection::rectsOn(size_t page) const {
    const auto [it, isNew] = rects.try_emplace(page);
    if (isNew && page < view.pageCount()) {
        std::shared_lock lock(*view.getSession().getDocument());
        const Text* text = textOf(*view.getPage(page));
        if (const auto part = text ? rangeOn(page, *text) : std::nullopt) {
            for (const md::Rect& r: md::placeRects(*text, *part)) {
                it->second.emplace_back(r.x, r.y, r.width, r.height);
            }
        }
    }
    return it->second;
}

QRectF DrawnTextSelection::ends() const {
    if (!range) {
        return {};
    }
    // (the selection may begin at the end of a page, with nothing of it there: the next one then, and so at its end)
    size_t first = range->first.page;
    size_t last = range->second.page;
    while (first < last && rectsOn(first).empty()) {
        ++first;
    }
    while (last > first && rectsOn(last).empty()) {
        --last;
    }
    if (rectsOn(first).empty() || rectsOn(last).empty()) {
        return {};
    }
    return QRectF(onView(view, first, rectsOn(first).front()).topLeft(),
                  onView(view, last, rectsOn(last).back()).bottomRight());
}

QRectF DrawnTextSelection::box() const {
    if (!range) {
        return {};
    }
    QRectF box;
    for (const size_t i: {range->first.page, range->second.page}) {
        if (const QRectF part = around(rectsOn(i)); !part.isNull()) {
            box |= onView(view, i, part);
        }
    }
    for (size_t i = range->first.page + 1; i < range->second.page; ++i) {
        box |= view.pageViewRect(i);
    }
    return box;
}

bool DrawnTextSelection::contains(QPointF at) const {
    CanvasPage* page = range ? view.pageAt(at) : nullptr;
    const auto index = page ? view.indexOf(page) : std::nullopt;
    if (!index || *index < range->first.page || *index > range->second.page) {
        return false;
    }
    constexpr double MARGIN = 6;  // (as for PDF text: the edge of a word still counts as on it)
    const auto& lines = rectsOn(*index);
    return std::any_of(lines.begin(), lines.end(), [&](const QRectF& r) {
        return onView(view, *index, r).adjusted(-MARGIN, -MARGIN, MARGIN, MARGIN).contains(at);
    });
}

std::pair<size_t, QRectF> DrawnTextSelection::firstPart() const {
    if (!range) {
        return {};
    }
    size_t page = range->first.page;
    while (page < range->second.page && rectsOn(page).empty()) {
        ++page;
    }
    return {page, around(rectsOn(page))};
}

std::string DrawnTextSelection::text() const {
    std::string out;
    if (!range) {
        return out;
    }
    std::shared_lock lock(*view.getSession().getDocument());
    const bool oneText = range->first.page == range->second.page && md::inOneText({range->first.at, range->second.at});
    std::optional<std::string> before;  // (the source of the page before, when some of it is in)
    for (size_t i = range->first.page; i <= range->second.page && i < view.pageCount(); ++i) {
        const Text* text = textOf(*view.getPage(i));
        const auto part = text ? rangeOn(i, *text) : std::nullopt;
        if (!part) {
            continue;
        }
        if (before) {
            out += md::betweenPages(*before, text->getText());
        }
        out += md::copiedText(*text, *part, !oneText, before.has_value());
        before = text->getText();
    }
    return out;
}

}  // namespace xqt
