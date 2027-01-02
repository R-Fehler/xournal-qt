#include "StickyNote.h"

#include "CollectedCard.h"
#include "Comments.h"
#include "InlineMarkdown.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <shared_mutex>
#include <unordered_set>

#include <cairo.h>

#include "config.h"
#include "control/Control.h"
#include "control/layer/LayerController.h"
#include "model/Document.h"
#include "model/Element.h"
#include "model/Image.h"
#include "model/Link.h"
#include "model/MarkdownText.h"
#include "model/TexImage.h"
#include "model/Text.h"
#include "model/Point.h"
#include "model/Stroke.h"
#include "model/XojPage.h"
#include "render/ElementFilter.h"
#include "render/PageRaster.h"
#include "undo/InsertLayerUndoAction.h"
#include "undo/RemoveLayerUndoAction.h"
#include "util/Range.h"
#include "util/serializing/BinObjectEncoding.h"
#include "util/serializing/InputStreamException.h"
#include "util/serializing/ObjectInputStream.h"
#include "util/serializing/ObjectOutputStream.h"
#include "view/LayerView.h"
#include "view/View.h"

using xoj::util::Rectangle;

namespace xqt::sticky {

const std::vector<Color>& presetColors() {
    // Pastel yellow, pink, blue, green, orange (Material 100 shades): light enough for dark ink on them; white
    static const std::vector<Color> colors{Color(0xff, 0xf5, 0x9d), Color(0xf8, 0xbb, 0xd0), Color(0xb3, 0xe5, 0xfc),
                                           Color(0xc8, 0xe6, 0xc9), Color(0xff, 0xe0, 0xb2),
                                           Color(0xff, 0xff, 0xff)};
    return colors;
}

bool isNoteName(const std::string& name) { return name == LAYER_NAME || name == COVER_LAYER_NAME; }

const Stroke* paperOf(const Layer& layer) {
    if (!layer.hasName() || !isNoteName(layer.getName())) {
        return nullptr;
    }
    const auto elements = layer.getElementsView();
    if (elements.size() == 0 || elements.front()->getType() != ELEMENT_STROKE) {
        return nullptr;
    }
    const auto* paper = static_cast<const Stroke*>(elements.front());
    if (paper->getFill() < 0 || paper->getPointCount() < 4) {
        return nullptr;  // (not a filled shape: an ordinary layer of that name)
    }
    return paper;
}

bool isNote(const Layer& layer) { return paperOf(layer) != nullptr; }

namespace {
Rectangle<double> rectOf(const Stroke& paper) {
    double x0 = std::numeric_limits<double>::max();
    double y0 = x0;
    double x1 = std::numeric_limits<double>::lowest();
    double y1 = x1;
    for (const Point& p: paper.getPointVector()) {
        x0 = std::min(x0, p.x);
        y0 = std::min(y0, p.y);
        x1 = std::max(x1, p.x);
        y1 = std::max(y1, p.y);
    }
    return {x0, y0, x1 - x0, y1 - y0};
}

std::vector<Point> paperPoints(const Rectangle<double>& r) {
    const double x1 = r.x + r.width;
    const double y1 = r.y + r.height;
    return {Point(r.x, r.y), Point(x1, r.y), Point(x1, y1), Point(r.x, y1), Point(r.x, r.y)};
}

bool contains(const Rectangle<double>& r, double x, double y) {
    return x >= r.x && x <= r.x + r.width && y >= r.y && y <= r.y + r.height;
}

std::mutex peekMutex;
std::unordered_set<const Layer*> peeking;

// The shadow under a note (points): a little to the bottom right, soft. A blur without a bitmap: three rectangles of
// low opacity, each reaching a little further, so that the shade fades outwards (a few paths in a PDF, little to fill
// on a screen). Its cost is measured by StickyNoteTest.benchmarkTheLook (qt/docs/features/sticky-notes.md).
constexpr double SHADOW_DX = 0.8;
constexpr double SHADOW_DY = 1.4;
constexpr int SHADOW_RINGS = 3;
constexpr double SHADOW_STEP = 0.8;
constexpr double SHADOW_ALPHA = 0.055;  ///< each one's (black): about 16 % where all three lie
static_assert(SHADOW_DY + SHADOW_RINGS * SHADOW_STEP <= DRAWN_MARGIN && SHADOW_DX <= SHADOW_DY);

std::atomic<Finish> finishNow{Finish::Full};

void drawShadow(cairo_t* cr, const Rectangle<double>& r) {
    const double x1 = r.x + r.width;
    const double y1 = r.y + r.height;
    cairo_save(cr);
    cairo_set_source_rgba(cr, 0, 0, 0, SHADOW_ALPHA);
    // Each reaches a step further out at the bottom and the right and begins a step nearer the other corners (the
    // shade fades there): nothing shows above or left of the note. Only what the paper does not hide is filled: a
    // strip at the right and one at the bottom (boxes: cairo's quickest fill).
    for (int i = 1; i <= SHADOW_RINGS; ++i) {
        const double out = i * SHADOW_STEP;
        const double in = (SHADOW_RINGS + 1 - i) * SHADOW_STEP;
        const double right = x1 + SHADOW_DX + out;
        const double bottom = y1 + SHADOW_DY + out;
        cairo_rectangle(cr, x1, r.y + SHADOW_DY + in, right - x1, y1 - (r.y + SHADOW_DY + in));
        cairo_rectangle(cr, r.x + SHADOW_DX + in, y1, right - (r.x + SHADOW_DX + in), bottom - y1);
        cairo_fill(cr);
    }
    cairo_restore(cr);
}

/// The paper's outline as a path (its points: a rectangle, unless upstream Xournal++ changed it)
void paperPath(cairo_t* cr, const Stroke& paper) {
    cairo_new_path(cr);
    for (const Point& p: paper.getPointVector()) {
        cairo_line_to(cr, p.x, p.y);
    }
    cairo_close_path(cr);
}
}  // namespace

Color edgeColor(Color paper) {
    const auto shade = [](uint8_t c) { return static_cast<uint8_t>(std::lround(c * EDGE_SHADE)); };
    return Color(shade(paper.red), shade(paper.green), shade(paper.blue));
}

Rectangle<double> drawnRect(const Rectangle<double>& r) {
    return {r.x - DRAWN_MARGIN, r.y - DRAWN_MARGIN, r.width + 2 * DRAWN_MARGIN, r.height + 2 * DRAWN_MARGIN};
}

void setFinish(Finish finish) { finishNow.store(finish, std::memory_order_relaxed); }

std::optional<Look> lookOf(const Layer& layer) {
    const Stroke* paper = paperOf(layer);
    if (!paper) {
        return std::nullopt;
    }
    Look look;
    look.rect = rectOf(*paper);
    look.color = paper->getColor();
    look.cover = layer.getName() == COVER_LAYER_NAME;
    return look;
}

Layer* makeNote(const Look& look) {
    auto* layer = new Layer();
    layer->setName(look.cover ? COVER_LAYER_NAME : LAYER_NAME);
    auto paper = std::make_unique<Stroke>();
    paper->setToolType(StrokeTool::PEN);
    paper->setWidth(PAPER_WIDTH);
    paper->setColor(look.color);
    paper->setFill(255);
    paper->setPointVector(paperPoints(look.rect));
    layer->addElement(std::move(paper));
    return layer;
}

void applyLook(Layer& layer, const Look& from, const Look& to) {
    auto& elements = layer.getElements();
    if (elements.empty() || elements.front()->getType() != ELEMENT_STROKE) {
        return;
    }
    Text* text = textOf(layer);  // (found at the old place: the paper and the text still agree)
    auto* paper = static_cast<Stroke*>(elements.front().get());
    paper->setPointVector(paperPoints(to.rect));
    paper->setColor(to.color);
    const double dx = to.rect.x - from.rect.x;
    const double dy = to.rect.y - from.rect.y;
    if (dx != 0 || dy != 0) {
        for (size_t i = 1; i < elements.size(); ++i) {
            elements[i]->move(dx, dy);
        }
    }
    if (const double width = textWidth(layer, to); text && text->getWrap() != width) {
        text->setWrap(width);  // the note's text flows in its new width (ink and pictures keep their size)
    }
    if (to.rect.width != from.rect.width || to.rect.height != from.rect.height) {
        collected::layOut(layer, to.rect);  // (a card's footer keeps to its bottom)
    }
    // (last: a new name flags the layer's texts again, which needs the text at its place on the paper)
    if (const char* name = to.cover ? COVER_LAYER_NAME : LAYER_NAME; layer.getName() != name) {
        layer.setName(name);
    }
}

void changeLook(Document& doc, const PageRef& page, Layer& layer, const Look& from, const Look& to) {
    {
        std::unique_lock lock(doc);
        applyLook(layer, from, to);
    }
    // Only the note shows (the content is clipped to it): the old and the new place
    Rectangle<double> area = from.rect;
    area.unite(to.rect);
    Range range(area);
    range.addPadding(DRAWN_MARGIN + 1);  // (its shadow)
    page->fireRangeChanged(range);
}

Layer* noteAt(const XojPage& page, double x, double y) {
    const auto layers = page.getLayersView();
    for (auto it = layers.rbegin(); it != layers.rend(); ++it) {
        Layer* layer = const_cast<Layer*>(*it);
        if (!layer->isVisible()) {
            continue;
        }
        if (const Stroke* paper = paperOf(*layer);
            paper && contains(rectOf(*paper), x, y) && !comments::isResolved(*layer)) {
            return layer;
        }
    }
    return nullptr;
}

Layer* openNoteAt(const XojPage& page, double x, double y) {
    Layer* note = noteAt(page, x, y);
    return note && note->getName() != COVER_LAYER_NAME ? note : nullptr;
}

xoj::util::Point<double> textOrigin(const Look& look) {
    return {look.rect.x + TEXT_PADDING, look.rect.y + TEXT_PADDING};
}

double textWidth(const Look& look) { return std::max(MIN_TEXT_WIDTH, look.rect.width - 2 * TEXT_PADDING); }

double textWidth(const Layer& note, const Look& look) {
    return collected::isCard(note) ? collected::textWidth(look.rect.width) : textWidth(look);
}

bool isNoteText(const Layer& layer, const Text& text) {
    if (text.getWrap() <= 0 || collected::isFooter(text)) {
        return false;
    }
    const Stroke* paper = paperOf(layer);
    if (!paper) {
        return false;
    }
    const Rectangle<double> r = rectOf(*paper);
    const auto& at = text.getTransformation().shift;
    return std::abs(at.x - (r.x + TEXT_PADDING)) < 0.5 && std::abs(at.y - (r.y + TEXT_PADDING)) < 0.5;
}

Text* textOf(const Layer& layer) {
    if (!isNote(layer)) {
        return nullptr;
    }
    for (const Element* e: layer.getElementsView()) {
        if (e->getType() == ELEMENT_TEXT && isNoteText(layer, *static_cast<const Text*>(e))) {
            return const_cast<Text*>(static_cast<const Text*>(e));
        }
    }
    return nullptr;
}

bool hasNotes(const XojPage& page, bool visibleOnly) {
    for (const Layer* layer: page.getLayersView()) {
        if ((!visibleOnly || layer->isVisible()) && isNote(*layer) && !comments::isResolved(*layer)) {
            return true;
        }
    }
    return false;
}

namespace {
thread_local std::optional<Rectangle<double>> changingNote;

/// The clipboard's note: its layer's name, then each element in a stream of its own. Upstream's ObjectInputStream
/// copies its whole buffer for each stroke it reads (ObjectInputStream::readData), so one stream for a note with
/// hundreds of strokes took quadratic time (15 ms to read a note with 300 strokes, now 1-3 ms). The name changed
/// with the format: a note copied by an older version is not pasted (not misread).
/// 3: with the elements' groups (qt/docs/features/groups.md), 4: with their data (ElementData.h)
constexpr const char* CLIPBOARD_OBJECT = "StickyNote4";
}  // namespace

NoteLayerChange::NoteLayerChange(const Layer& layer): before(changingNote) {
    if (const auto look = lookOf(layer)) {
        changingNote = drawnRect(look->rect);
    } else {
        changingNote.reset();
    }
}

NoteLayerChange::~NoteLayerChange() { changingNote = before; }

std::optional<Rectangle<double>> changingNoteArea() { return changingNote; }

Layer::Index layerIdOf(const XojPage& page, const Layer* layer) {
    const auto layers = page.getLayersView();
    for (size_t i = 0; i < layers.size(); ++i) {
        if (layers[i] == layer) {
            return i + 1;
        }
    }
    return 0;
}

namespace {
/// The notes that stay selected (holdLayer); the UI thread's
std::unordered_set<const Layer*> held;
}  // namespace

void holdLayer(const Layer* layer, bool hold) {
    if (hold) {
        held.insert(layer);
    } else {
        held.erase(layer);
    }
}

bool leaveNoteLayer(Document& doc, const PageRef& page) {
    if (!page) {
        return false;
    }
    std::unique_lock lock(doc);
    const Layer::Index selected = page->getSelectedLayerId();
    const auto layers = page->getLayersView();
    if (selected == 0 || selected > layers.size() || !isNote(*layers[selected - 1]) ||
        held.count(layers[selected - 1])) {
        return false;
    }
    for (size_t i = layers.size(); i > 0; --i) {
        if (!isNote(*layers[i - 1])) {
            page->setSelectedLayerId(i);
            return true;
        }
    }
    // Only notes on this page: a layer for the page's own ink, below them
    auto& all = page->getLayers();  // (XojPage::insertLayer is for the LayerController)
    all.insert(all.begin(), new Layer());
    page->setSelectedLayerId(1);
    return true;
}

void setPeeking(const Layer* layer, bool peek) {
    std::lock_guard lock(peekMutex);
    if (peek) {
        peeking.insert(layer);
    } else {
        peeking.erase(layer);
    }
}

bool isPeeking(const Layer* layer) {
    std::lock_guard lock(peekMutex);
    return peeking.count(layer) > 0;
}

void drawMoreBelow(cairo_t* cr, const Rectangle<double>& rect, Color paper) {
    const double side = std::min({7.0, rect.width / 6, rect.height / 6});
    const double cx = rect.x + rect.width - TEXT_PADDING / 2 - side / 2;
    const double by = rect.y + rect.height - 2;
    const Color more = edgeColor(paper);
    cairo_save(cr);
    cairo_move_to(cr, cx - side / 2, by - side * 0.6);
    cairo_line_to(cr, cx + side / 2, by - side * 0.6);
    cairo_line_to(cr, cx, by);
    cairo_close_path(cr);
    cairo_set_source_rgb(cr, more.red / 255.0, more.green / 255.0, more.blue / 255.0);
    cairo_fill(cr);
    cairo_restore(cr);
}

bool draw(const Layer& layer, const xoj::view::Context& ctx) {
    const render::ElementFilter* filter = render::currentFilter();  // (the replay: what is shown at its moment)
    const Stroke* paper = paperOf(layer);
    if (!paper) {
        if (filter) {
            render::drawLayer(layer, ctx, *filter);
            return true;
        }
        return false;
    }
    if (filter && !filter->shows(paper)) {
        return true;  // (the note is not there yet)
    }
    // A comment's card (Comments.h): quiet, so that the notes placed by hand stay the prominent ones
    const std::optional<comments::Card> card = comments::cardOf(layer);
    if (card && card->resolved) {
        return true;
    }
    cairo_t* cr = ctx.cr;
    double minX = 0;
    double minY = 0;
    double maxX = 0;
    double maxY = 0;
    cairo_clip_extents(cr, &minX, &minY, &maxX, &maxY);
    const Rectangle<double> rect = rectOf(*paper);
    const Rectangle<double> drawn = drawnRect(rect);
    if (drawn.x > maxX || drawn.y > maxY || drawn.x + drawn.width < minX || drawn.y + drawn.height < minY) {
        return true;  // (nothing of the note in the area drawn: nothing of its content either)
    }
    const Finish finish = card ? Finish::Flat : finishNow.load(std::memory_order_relaxed);
    const bool screen = PageRaster::drawingForScreen();
    const bool cover = layer.getName() == COVER_LAYER_NAME;
    const bool peek = screen && cover && isPeeking(&layer);
    const ColorU8 c = paper->getColor();

    cairo_save(cr);
    if (peek) {
        cairo_push_group(cr);
    }
    // Only an area inside the paper drawn again (what is written on it): no edge, no shadow to draw
    const double inset = EDGE_WIDTH;
    const bool inside = minX >= rect.x + inset && minY >= rect.y + inset && maxX <= rect.x + rect.width - inset &&
                        maxY <= rect.y + rect.height - inset;
    if (card) {
        cairo_rectangle(cr, rect.x, rect.y, rect.width, rect.height);
        cairo_set_source_rgb(cr, c.red / 255.0, c.green / 255.0, c.blue / 255.0);
        cairo_fill(cr);
        const Color bar = card->color;
        cairo_rectangle(cr, rect.x, rect.y, comments::BAR_WIDTH, rect.height);
        cairo_set_source_rgb(cr, bar.red / 255.0, bar.green / 255.0, bar.blue / 255.0);
        cairo_fill(cr);
    } else if (finish == Finish::Flat) {
        xoj::view::ElementView::createFromElement(paper)->draw(ctx);
    } else {
        if (finish == Finish::Full && !inside) {
            drawShadow(cr, rect);
        }
        paperPath(cr, *paper);
        cairo_set_source_rgba(cr, c.red / 255.0, c.green / 255.0, c.blue / 255.0, paper->getFill() / 255.0);
        cairo_fill(cr);
    }
    if (const auto collectedCard = collected::cardOf(layer)) {
        const Color bar = collectedCard->color;
        cairo_rectangle(cr, rect.x, rect.y, collected::BAR_WIDTH, rect.height);
        cairo_set_source_rgb(cr, bar.red / 255.0, bar.green / 255.0, bar.blue / 255.0);
        cairo_fill(cr);
    }
    const bool contentShows = rect.x <= maxX && rect.y <= maxY && rect.x + rect.width >= minX &&
                              rect.y + rect.height >= minY;
    if (contentShows) {
        cairo_save(cr);
        cairo_rectangle(cr, rect.x, rect.y, rect.width, rect.height);
        cairo_clip(cr);
        cairo_clip_extents(cr, &minX, &minY, &maxX, &maxY);
        const auto elements = layer.getElementsView();
        for (size_t i = 1; i < elements.size(); ++i) {
            const Element* e = elements[i];
            if ((!filter || filter->shows(e)) && e->intersectsArea(minX, minY, maxX - minX, maxY - minY)) {
                xoj::view::ElementView::createFromElement(e)->draw(ctx);
            }
        }
        cairo_restore(cr);
    }
    if (screen && !peek) {
        // The note's text goes on below its bottom (clipped): a small triangle at the bottom right says so
        if (const Text* text = textOf(layer); text && !text->getText().empty()) {
            const auto box = text->getBoundingBox();  // (as big as it is drawn: the Markdown sizer)
            if (box.y + box.height > rect.y + rect.height + 0.5) {
                drawMoreBelow(cr, rect, paper->getColor());
            }
        }
    }
    const Color edge = edgeColor(paper->getColor());
    const double er = edge.red / 255.0;
    const double eg = edge.green / 255.0;
    const double eb = edge.blue / 255.0;
    if (finish != Finish::Flat && !inside) {
        // The paper's edge, over what is written on it: a darker shade of its color, as a paper note's edge looks
        paperPath(cr, *paper);
        cairo_set_line_width(cr, EDGE_WIDTH);
        cairo_set_line_join(cr, CAIRO_LINE_JOIN_MITER);
        cairo_set_source_rgb(cr, er, eg, eb);
        cairo_stroke(cr);
    }
    if (screen && cover) {
        // A folded corner: this note covers (the pen does not write on it, a tap lets it peek)
        const double side = std::min({16.0, rect.width / 4, rect.height / 4});
        const double x1 = rect.x + rect.width;
        cairo_move_to(cr, x1 - side, rect.y);
        cairo_line_to(cr, x1, rect.y + side);
        cairo_line_to(cr, x1 - side, rect.y + side);
        cairo_close_path(cr);
        cairo_set_source_rgb(cr, c.red / 255.0 * 0.8, c.green / 255.0 * 0.8, c.blue / 255.0 * 0.8);
        cairo_fill(cr);
    }
    if (peek) {
        cairo_pop_group_to_source(cr);
        cairo_paint_with_alpha(cr, 0.25);
        // Its edge stays, dashed: where it goes back to when tapped again
        double px = 1;
        double py = 0;
        cairo_device_to_user_distance(cr, &px, &py);
        const double pixel = std::hypot(px, py);
        const double dash[] = {4 * pixel, 3 * pixel};
        cairo_set_dash(cr, dash, 2, 0);
        cairo_set_line_width(cr, 1.5 * pixel);
        cairo_set_source_rgb(cr, er * 0.8, eg * 0.8, eb * 0.8);
        cairo_rectangle(cr, rect.x, rect.y, rect.width, rect.height);
        cairo_stroke(cr);
    }
    cairo_restore(cr);
    return true;
}

void installDrawer() {
    xoj::view::layerDrawer.store(&draw);
    // (a note's text is a Markdown text; and a text marked as one in its data: InlineMarkdown.h)
    xoj::markdown::classifier.store(
            +[](const Layer& layer, const Text& text) { return isNoteText(layer, text) || md::isInlineMarkdown(text); },
            std::memory_order_release);
}

NoteUndoAction::NoteUndoAction(const PageRef& page, Layer* layer, const Look& before, const Look& after,
                               std::string text):
        UndoAction("StickyNoteUndoAction"), layer(layer), before(before), after(after), text(std::move(text)) {
    this->page = page;
}

bool NoteUndoAction::undo(Control* control) {
    changeLook(*control->getDocument(), page, *layer, after, before);
    this->undone = true;
    return true;
}

bool NoteUndoAction::redo(Control* control) {
    changeLook(*control->getDocument(), page, *layer, before, after);
    this->undone = false;
    return true;
}

// --- placed and deleted ---------------------------------------------------------------------------------------

namespace {
/// Upstream's undo of a placed or deleted layer, named after what was done, drawing only the note's part of the page
/// again (NoteLayerChange)
class InsertNoteUndoAction final: public InsertLayerUndoAction {
public:
    InsertNoteUndoAction(LayerController* layers, const PageRef& page, Layer* layer, Layer::Index position,
                         std::string text):
            InsertLayerUndoAction(layers, page, layer, position), note(layer), text(std::move(text)) {}
    std::string getText() override { return text; }
    bool undo(Control* control) override {
        NoteLayerChange change(*note);
        return InsertLayerUndoAction::undo(control);
    }
    bool redo(Control* control) override {
        NoteLayerChange change(*note);
        return InsertLayerUndoAction::redo(control);
    }

private:
    Layer* note;
    std::string text;
};
class RemoveNoteUndoAction final: public RemoveLayerUndoAction {
public:
    RemoveNoteUndoAction(LayerController* layers, const PageRef& page, Layer* layer, Layer::Index position,
                         std::string text):
            RemoveLayerUndoAction(layers, page, layer, position), note(layer), text(std::move(text)) {}
    std::string getText() override { return text.empty() ? RemoveLayerUndoAction::getText() : text; }
    bool undo(Control* control) override {
        NoteLayerChange change(*note);
        return RemoveLayerUndoAction::undo(control);
    }
    bool redo(Control* control) override {
        NoteLayerChange change(*note);
        return RemoveLayerUndoAction::redo(control);
    }

private:
    Layer* note;
    std::string text;
};
}  // namespace

std::unique_ptr<UndoAction> insertUndo(LayerController* layers, const PageRef& page, Layer* layer,
                                       Layer::Index position, std::string text) {
    return std::make_unique<InsertNoteUndoAction>(layers, page, layer, position, std::move(text));
}

std::unique_ptr<UndoAction> removeUndo(LayerController* layers, const PageRef& page, Layer* layer,
                                       Layer::Index position, std::string text) {
    return std::make_unique<RemoveNoteUndoAction>(layers, page, layer, position, std::move(text));
}

// --- to another page ------------------------------------------------------------------------------------------

NotePageUndoAction::NotePageUndoAction(LayerController* layers, Layer* layer, Place from, Place to, std::string text):
        UndoAction("StickyNotePageUndoAction"),
        layers(layers),
        layer(layer),
        from(std::move(from)),
        to(std::move(to)),
        text(std::move(text)) {
    this->page = this->to.page;
}

void NotePageUndoAction::move(LayerController* layers, Document& doc, Layer* layer, const Place& from,
                              const Place& to) {
    {
        NoteLayerChange change(*layer);  // (only the note's part of the page is drawn again)
        layers->removeLayer(from.page, layer);  // (locks the document)
    }
    {
        std::unique_lock lock(doc);
        applyLook(*layer, from.look, to.look);
    }
    {
        NoteLayerChange change(*layer);
        layers->insertLayer(to.page, layer, to.position);
    }
    leaveNoteLayer(doc, from.page);
    leaveNoteLayer(doc, to.page);
}

bool NotePageUndoAction::undo(Control* control) {
    move(layers, *control->getDocument(), layer, to, from);
    this->undone = true;
    return true;
}

bool NotePageUndoAction::redo(Control* control) {
    move(layers, *control->getDocument(), layer, from, to);
    this->undone = false;
    return true;
}

// --- content moved between layers ----------------------------------------------------------------------------

ContentMoveUndoAction::ContentMoveUndoAction(const PageRef& page, std::vector<Element*> elements, Layer* from,
                                             std::vector<Element::Index> indices, Layer* to, double dx, double dy,
                                             std::string text):
        UndoAction("StickyNoteContentMoveUndoAction"),
        elements(std::move(elements)),
        from(from),
        indices(std::move(indices)),
        to(to),
        dx(dx),
        dy(dy),
        text(std::move(text)) {
    this->page = page;
}

bool ContentMoveUndoAction::undo(Control* control) {
    {
        std::unique_lock lock(*control->getDocument());
        std::vector<ElementPtr> owned;
        owned.reserve(elements.size());
        for (Element* e: elements) {
            owned.push_back(to->removeElement(e).e);
            e->move(-dx, -dy);
        }
        // (back at their places, from the lowest up: as upstream's undo of a deletion)
        for (size_t i = 0; i < owned.size(); ++i) {
            if (!owned[i]) {
                continue;
            }
            if (indices[i] == Element::InvalidIndex) {
                from->addElement(std::move(owned[i]));
            } else {
                from->insertElement(std::move(owned[i]), indices[i]);
            }
        }
    }
    repaint(-dx, -dy);
    this->undone = true;
    return true;
}

bool ContentMoveUndoAction::redo(Control* control) {
    {
        std::unique_lock lock(*control->getDocument());
        for (Element* e: elements) {
            if (auto owned = from->removeElement(e).e) {
                owned->move(dx, dy);
                to->addElement(std::move(owned));
            }
        }
    }
    repaint(dx, dy);
    this->undone = false;
    return true;
}

void ContentMoveUndoAction::repaint(double mx, double my) const {
    if (elements.empty()) {
        return;
    }
    // Where they were and where they are now (a note shows only on its paper: the notes are drawn again there)
    Range range;
    for (const Element* e: elements) {
        range = range.unite(Range(e->getBoundingBox()));
    }
    Range before = range;
    before.translate(-mx, -my);
    range = range.unite(before);
    range.addPadding(DRAWN_MARGIN + 1);
    page->fireRangeChanged(range);
}

// --- the clipboard -------------------------------------------------------------------------------------------------

namespace {
/// An element in a stream of its own, written into `out` (see CLIPBOARD_OBJECT)
void writeElement(ObjectOutputStream& out, const Element& e) {
    ObjectOutputStream one(new BinObjectEncoding());
    e.serialize(one);
    GString* bytes = one.stealData();
    out.writeImage(std::string_view(bytes->str, bytes->len));
    g_string_free(bytes, TRUE);
    out.writeUInt(e.getGroup());  // (not in upstream's serialization: qt/docs/features/groups.md)
    out.writeString(e.getData());  // (nor this: ElementData.h)
}
/// An element written by writeElement (nullptr: not one)
ElementPtr readElement(ObjectInputStream& in) {
    const std::string bytes = in.readImage();
    const uint32_t group = in.readUInt();
    const std::string data = in.readString();
    ObjectInputStream one;
    if (!one.read(bytes.data(), bytes.size())) {
        return nullptr;
    }
    const std::string type = one.getNextObjectName();
    ElementPtr element;
    if (type == "Stroke") {
        element = std::make_unique<Stroke>();
    } else if (type == "Image") {
        element = std::make_unique<Image>();
    } else if (type == "TexImage") {
        element = std::make_unique<TexImage>();
    } else if (type == "Text") {
        element = std::make_unique<Text>();
    } else if (type == "Link") {
        element = std::make_unique<Link>();
    } else {
        return nullptr;
    }
    element->readSerialized(one);
    element->setGroup(group);
    element->setData(comments::withoutTie(data));  // (a copy belongs to no comment)
    return element;
}
}  // namespace

std::string serialize(const Layer& layer) {
    if (!isNote(layer)) {
        return {};
    }
    ObjectOutputStream out(new BinObjectEncoding());
    out.writeString(PROJECT_STRING);
    out.writeObject(CLIPBOARD_OBJECT);
    out.writeString(layer.getName());
    const auto elements = layer.getElementsView();
    out.writeSizeT(elements.size());
    for (const Element* e: elements) {
        writeElement(out, *e);  // (each in a stream of its own, see CLIPBOARD_OBJECT)
    }
    out.endObject();
    GString* data = out.stealData();
    std::string bytes(data->str, data->len);
    g_string_free(data, TRUE);
    return bytes;
}

std::unique_ptr<Layer> deserialize(const char* data, size_t size) {
    try {
        ObjectInputStream in;
        if (!in.read(data, size)) {
            return nullptr;
        }
        in.readString();  // (the version that wrote it: elements are read the same way since upstream 1.0)
        in.readObject(CLIPBOARD_OBJECT);
        auto layer = std::make_unique<Layer>();
        const std::string name = in.readString();
        if (!isNoteName(name)) {
            return nullptr;
        }
        layer->setName(name);
        const size_t count = in.readSizeT();
        for (size_t i = 0; i < count; ++i) {
            ElementPtr element = readElement(in);
            if (!element) {
                return nullptr;
            }
            layer->addElement(std::move(element));
        }
        in.endObject();
        if (!isNote(*layer)) {
            return nullptr;
        }
        return layer;
    } catch (const std::exception& e) {
        g_warning("Not a sticky note on the clipboard: %s", e.what());
        return nullptr;
    }
}

namespace {
bool sameRect(const Rectangle<double>& a, const Rectangle<double>& b) {
    return std::abs(a.x - b.x) < 0.5 && std::abs(a.y - b.y) < 0.5 && std::abs(a.width - b.width) < 0.5 &&
           std::abs(a.height - b.height) < 0.5;
}
/// Where a rectangle of this size goes on the page: its place moved inside the page, then a little further down and
/// right each time (up and left where the page ends) while `isTaken`, as a stack of copies
template <typename Taken>
Rectangle<double> placeInside(Rectangle<double> r, double pageWidth, double pageHeight, const Taken& isTaken) {
    const auto inside = [&](double x, double y) {
        return Rectangle<double>(std::clamp(x, 0.0, std::max(0.0, pageWidth - r.width)),
                                 std::clamp(y, 0.0, std::max(0.0, pageHeight - r.height)), r.width, r.height);
    };
    r = inside(r.x, r.y);
    constexpr double STEP = 16;
    if (!isTaken(r)) {
        return r;
    }
    for (const double dir: {1.0, -1.0}) {
        for (int i = 1; i <= 64; ++i) {
            if (const auto c = inside(r.x + dir * STEP * i, r.y + dir * STEP * i); !isTaken(c)) {
                return c;
            }
        }
    }
    return r;
}
}  // namespace

Rectangle<double> pastePlace(Rectangle<double> r, double pageWidth, double pageHeight,
                             const std::vector<Rectangle<double>>& taken) {
    r.width = std::clamp(r.width, std::min(MIN_SIDE, pageWidth), std::max(MIN_SIDE, pageWidth));
    r.height = std::clamp(r.height, std::min(MIN_SIDE, pageHeight), std::max(MIN_SIDE, pageHeight));
    return placeInside(r, pageWidth, pageHeight, [&](const Rectangle<double>& c) {
        return std::any_of(taken.begin(), taken.end(), [&](const Rectangle<double>& t) { return sameRect(t, c); });
    });
}

xoj::util::Point<double> groupPastePlace(const Rectangle<double>& bounds,
                                         const std::vector<Rectangle<double>>& notes, double pageWidth,
                                         double pageHeight, const std::vector<Rectangle<double>>& taken) {
    // (the whole selection keeps its size and layout: only moved, never made smaller)
    const Rectangle<double> placed = placeInside(bounds, pageWidth, pageHeight, [&](const Rectangle<double>& c) {
        const double dx = c.x - bounds.x;
        const double dy = c.y - bounds.y;
        return std::any_of(notes.begin(), notes.end(), [&](const Rectangle<double>& n) {
            const Rectangle<double> moved(n.x + dx, n.y + dy, n.width, n.height);
            return std::any_of(taken.begin(), taken.end(),
                               [&](const Rectangle<double>& t) { return sameRect(t, moved); });
        });
    });
    return {placed.x - bounds.x, placed.y - bounds.y};
}

// --- several notes and elements together ------------------------------------------------------------------------

namespace {
constexpr const char* GROUP_CLIPBOARD_OBJECT = "StickyGroup3";  // (2: with the elements' groups, 3: with their data)
}

std::string serializeGroup(const Rectangle<double>& bounds, const std::vector<const Layer*>& notes,
                           const std::vector<const Element*>& elements) {
    ObjectOutputStream out(new BinObjectEncoding());
    out.writeString(PROJECT_STRING);
    out.writeObject(GROUP_CLIPBOARD_OBJECT);
    out.writeDouble(bounds.x);
    out.writeDouble(bounds.y);
    out.writeDouble(bounds.width);
    out.writeDouble(bounds.height);
    out.writeSizeT(notes.size());
    for (const Layer* note: notes) {
        const std::string bytes = serialize(*note);  // (a whole note, as it is copied alone)
        out.writeImage(bytes);
    }
    out.writeSizeT(elements.size());
    for (const Element* e: elements) {
        // (a Markdown box of the page goes into a page's Markdown layer when pasted: its layer made it one)
        out.writeInt(e->getType() == ELEMENT_TEXT && static_cast<const Text*>(e)->isMarkdown() ? 1 : 0);
        writeElement(out, *e);
    }
    out.endObject();
    GString* data = out.stealData();
    std::string bytes(data->str, data->len);
    g_string_free(data, TRUE);
    return bytes;
}

std::optional<Group> deserializeGroup(const char* data, size_t size) {
    try {
        ObjectInputStream in;
        if (!in.read(data, size)) {
            return std::nullopt;
        }
        in.readString();
        in.readObject(GROUP_CLIPBOARD_OBJECT);
        Group group;
        group.bounds.x = in.readDouble();
        group.bounds.y = in.readDouble();
        group.bounds.width = in.readDouble();
        group.bounds.height = in.readDouble();
        const size_t notes = in.readSizeT();
        for (size_t i = 0; i < notes; ++i) {
            const std::string bytes = in.readImage();
            auto note = deserialize(bytes.data(), bytes.size());
            if (!note) {
                return std::nullopt;
            }
            group.notes.push_back(std::move(note));
        }
        const size_t elements = in.readSizeT();
        for (size_t i = 0; i < elements; ++i) {
            const bool markdown = in.readInt() != 0;
            ElementPtr element = readElement(in);
            if (!element) {
                return std::nullopt;
            }
            group.elements.push_back(std::move(element));
            group.markdown.push_back(markdown);
        }
        in.endObject();
        return group;
    } catch (const std::exception& e) {
        g_warning("Not a selection of sticky notes on the clipboard: %s", e.what());
        return std::nullopt;
    }
}

// --- undo steps -----------------------------------------------------------------------------------------------

UndoSteps::UndoSteps(std::string text): UndoAction("StickyUndoSteps"), text(std::move(text)) {}

void UndoSteps::add(std::unique_ptr<UndoAction> step) {
    for (const PageRef& p: step->getPages()) {
        if (p && std::find(pages.begin(), pages.end(), p) == pages.end()) {
            pages.push_back(p);
        }
    }
    steps.push_back(std::move(step));
}

std::vector<PageRef> UndoSteps::getPages() { return pages; }

bool UndoSteps::undo(Control* control) {
    bool ok = true;
    for (auto it = steps.rbegin(); it != steps.rend(); ++it) {
        ok = (*it)->undo(control) && ok;
    }
    this->undone = true;
    return ok;
}

bool UndoSteps::redo(Control* control) {
    bool ok = true;
    for (auto& step: steps) {
        ok = step->redo(control) && ok;
    }
    this->undone = false;
    return ok;
}

}  // namespace xqt::sticky
