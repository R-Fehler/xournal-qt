#include "Comments.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <shared_mutex>

#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>

#include "control/Control.h"
#include "control/layer/LayerController.h"
#include "model/Document.h"
#include "model/Element.h"
#include "model/Layer.h"
#include "model/MarkdownText.h"
#include "model/Point.h"
#include "model/Stroke.h"
#include "model/Text.h"
#include "model/XojPage.h"
#include "undo/DeleteUndoAction.h"
#include "undo/UndoAction.h"
#include "undo/UndoRedoHandler.h"
#include "util/Range.h"

#include "DocumentSession.h"
#include "ElementTimes.h"
#include "PageNoteSpace.h"
#include "SequenceUndoAction.h"
#include "StickyNote.h"

using xoj::util::Rectangle;

namespace xqt::comments {

namespace {
std::string tr(const char* text) { return QCoreApplication::translate("Comments", text).toStdString(); }

uint32_t rgbOf(Color c) { return uint32_t(c) & 0xffffffU; }

QRectF rectOf(const Rectangle<double>& r) { return {r.x, r.y, r.width, r.height}; }

// --- the data ------------------------------------------------------------------------------------------------------

std::optional<QJsonObject> tieOf(const std::string& data) {
    if (data.find(KEY) == std::string::npos) {
        return std::nullopt;  // (most elements: no parse)
    }
    const QJsonValue v = QJsonDocument::fromJson(QByteArray::fromStdString(data)).object().value(QLatin1String(KEY));
    return v.isObject() ? std::optional(v.toObject()) : std::nullopt;
}

std::string withTie(const std::string& data, const QJsonObject& tie) {
    QJsonObject all = QJsonDocument::fromJson(QByteArray::fromStdString(data)).object();
    all.insert(QLatin1String(KEY), tie);
    return QJsonDocument(all).toJson(QJsonDocument::Compact).toStdString();
}

std::string withCard(const std::string& data, const Card& c) {
    QJsonObject tie{{"id", QString::fromStdString(c.id)},
                    {"color", QStringLiteral("#%1").arg(rgbOf(c.color), 6, 16, QLatin1Char('0'))}};
    if (c.resolved) {
        tie.insert("resolved", true);
    }
    if (c.space) {
        tie.insert("space", QJsonObject{{"side", c.space->left ? "left" : "right"},
                                        {"before", c.space->before},
                                        {"added", c.space->added}});
    }
    return withTie(data, tie);
}

std::string withMark(const std::string& data, const Mark& m) {
    QJsonObject tie{{"id", QString::fromStdString(m.id)}};
    if (m.own) {
        tie.insert("own", true);
    }
    return withTie(data, tie);
}

void fireArea(const PageRef& page, const QRectF& area) {
    Range range(area.left(), area.top(), area.right(), area.bottom());
    range.addPadding(sticky::DRAWN_MARGIN + 1);
    page->fireRangeChanged(range);
}

/// The data of elements changed (a tie made, changed or taken away); a card's layer is hidden or shown with it
class DataUndoAction final: public UndoAction {
public:
    struct Change {
        Element* element;
        std::string before, after;
    };
    DataUndoAction(const PageRef& page, Layer* card, std::vector<Change> changes):
            UndoAction("CommentDataUndoAction"), card(card), changes(std::move(changes)) {
        this->page = page;
    }
    bool undo(Control* control) override {
        set(control, false);
        undone = true;
        return true;
    }
    bool redo(Control* control) override {
        set(control, true);
        undone = false;
        return true;
    }
    std::string getText() override { return tr("Comment"); }

private:
    void set(Control* control, bool forward) {
        QRectF area;
        {
            std::unique_lock lock(*control->getDocument());
            for (const Change& c: changes) {
                c.element->setData(forward ? c.after : c.before);
                area |= rectOf(c.element->getBoundingBox());
            }
            if (card) {
                card->setVisible(!isResolved(*card));
            }
        }
        fireArea(page, area);
    }
    Layer* card;
    std::vector<Change> changes;
};

/// Do a step now, and keep it for undo
void run(DocumentSession& session, UndoActionPtr step) {
    step->redo(&session);
    session.getUndoRedoHandler()->addUndoAction(std::move(step));
}

// --- the margins ---------------------------------------------------------------------------------------------------

struct Strip {
    double x = 0, width = 0;
};

Strip stripOf(const XojPage& page, bool left) {
    const NoteSpace& s = page.getNoteSpace();
    return left ? Strip{0, s.left} : Strip{page.getWidth() - s.right, s.right};
}

/// The width of a new card on a page of this size: a third of a portrait page, narrower on a flashcard
double cardWidth(const XojPage& page) {
    return std::round(std::clamp(notespace::slideSize(page).width() * 0.28, MIN_CARD_WIDTH, 200.0));
}

bool usable(const Strip& s) { return s.width >= MIN_CARD_WIDTH + 2 * GAP; }

/// What lies between x0 and x1: the notes shown, and every element of the other layers (hidden ones too: they come back)
std::vector<Rectangle<double>> takenIn(const XojPage& page, double x0, double x1, const Layer* except) {
    std::vector<Rectangle<double>> out;
    const auto add = [&](const Rectangle<double>& r) {
        if (r.x < x1 - 0.01 && r.x + r.width > x0 + 0.01) {
            out.push_back(r);
        }
    };
    for (const Layer* l: page.getLayersView()) {
        if (l == except || isResolved(*l)) {
            continue;
        }
        if (const auto look = sticky::lookOf(*l)) {
            add(look->rect);
            continue;
        }
        for (const Element* e: l->getElementsView()) {
            add(e->getBoundingBox());
        }
    }
    return out;
}

/// The free place of this height nearest to `y` in a column of the page (nothing: there is none)
std::optional<double> freeY(const std::vector<Rectangle<double>>& taken, double pageHeight, double height, double y) {
    const double last = pageHeight - GAP - height;
    if (last < GAP) {
        return std::nullopt;
    }
    std::vector<double> tries{std::clamp(y, GAP, last)};
    for (const auto& t: taken) {
        tries.push_back(t.y - GAP - height);
        tries.push_back(t.y + t.height + GAP);
    }
    std::optional<double> best;
    for (const double at: tries) {
        if (at < GAP - 0.01 || at > last + 0.01 || (best && std::abs(at - y) >= std::abs(*best - y))) {
            continue;
        }
        const bool free = std::none_of(taken.begin(), taken.end(), [&](const Rectangle<double>& t) {
            return at < t.y + t.height + GAP - 0.01 && at + height + GAP > t.y + 0.01;
        });
        if (free) {
            best = at;
        }
    }
    return best;
}

/// Space for notes on one side of a page, as a step (no message of the page actions when it is undone)
void setSpace(DocumentSession& session, const PageRef& page, bool left, double amount) {
    notespace::NoteSpaceUndoAction::Change c;
    {
        std::shared_lock lock(*session.getDocument());
        c.page = page;
        c.from = c.to = page->getNoteSpace();
        (left ? c.to.left : c.to.right) = amount;
        c.fromWidth = page->getWidth();
        c.fromHeight = c.toHeight = page->getHeight();
        c.toWidth = c.fromWidth + (c.to.left - c.from.left) + (c.to.right - c.from.right);
    }
    run(session, std::make_unique<notespace::NoteSpaceUndoAction>(std::vector{c}));
}

struct Place {
    Rectangle<double> rect;
    std::optional<Space> space;
};

/// Where a card of this height goes: at its mark in the right margin, else in the left one, else the nearest free
/// place of both. A margin is made where one is needed (a step; the mark moves with a left one).
Place placeFor(DocumentSession& session, const PageRef& page, const std::vector<Stroke*>& mark, double fallbackY,
               double height, const Layer* except) {
    struct Option {
        bool left = false;
        bool make = false;   ///< the margin is not there yet (or too narrow)
        double width = 0;    ///< the card's
        double before = 0;   ///< the margin's
        std::optional<double> y;
    };
    std::vector<Option> options;
    double wanted = 0;
    {
        std::shared_lock lock(*session.getDocument());
        wanted = mark.empty() ? fallbackY : boxOf(mark).top();
        const double width = cardWidth(*page);
        for (const bool left: {false, true}) {
            const Strip strip = stripOf(*page, left);
            Option o;
            o.left = left;
            o.before = strip.width;
            o.make = !usable(strip);
            if (o.make && !notespace::canHaveSpace(*page)) {
                continue;
            }
            o.width = o.make ? width : std::min(width, strip.width - 2 * GAP);
            // (where the card will be, in the page's places of now: a margin made grows outwards, beside the slide)
            const double x = o.make ? (left ? strip.width - GAP - o.width : strip.x + GAP) : strip.x + GAP;
            o.y = freeY(takenIn(*page, x, x + o.width, except), page->getHeight(), height, wanted);
            options.push_back(o);
        }
        if (options.empty()) {
            // A page that cannot have space (an image page): over the page, at its right edge
            const double w = std::min(width, page->getWidth());
            const double x = std::max(0.0, page->getWidth() - w - GAP);
            const double y = std::clamp(wanted, 0.0, std::max(0.0, page->getHeight() - height));
            return {{x, y, w, height}, {}};
        }
    }
    const Option* best = nullptr;
    for (const Option& o: options) {
        if (o.y && std::abs(*o.y - wanted) <= REACH) {
            best = &o;  // (at the mark: the right margin comes first)
            break;
        }
    }
    for (const bool make: {false, true}) {
        for (const Option& o: options) {
            if (!best && o.make == make && o.y) {
                best = &o;
            } else if (best && best->make == make && o.make == make && o.y && best->y &&
                       std::abs(*best->y - wanted) > REACH && std::abs(*o.y - wanted) < std::abs(*best->y - wanted)) {
                best = &o;
            }
        }
    }
    if (!best) {
        best = &options.front();  // (full: over what is there)
    }
    std::optional<Space> space;
    if (best->make) {
        const double amount = std::ceil(best->width + 2 * GAP);
        setSpace(session, page, best->left, amount);
        space = Space{best->left, best->before, amount - best->before};
    }
    std::shared_lock lock(*session.getDocument());
    const Strip strip = stripOf(*page, best->left);
    // The space that was added for the comments already on that side
    const auto layers = page->getLayersView();
    for (size_t i = 0; i < layers.size() && !space; ++i) {
        const auto c = layers[i] == except ? std::nullopt : cardOf(*layers[i]);
        if (c && !c->resolved && c->space && c->space->left == best->left &&
            std::abs(c->space->before + c->space->added - strip.width) < 0.5) {
            space = c->space;
        }
    }
    const double y = best->y.value_or(std::clamp(wanted, 0.0, std::max(0.0, page->getHeight() - height)));
    return {{strip.x + GAP, y, best->width, height}, space};
}

/// Take away the space that was added for comments, where nothing lies in it any more and it is as it was made
void releaseSpace(DocumentSession& session, const PageRef& page, const std::vector<Space>& spaces) {
    for (const Space& s: spaces) {
        {
            std::shared_lock lock(*session.getDocument());
            const Strip now = stripOf(*page, s.left);
            if (s.added <= 0 || std::abs(now.width - s.before - s.added) >= 0.5) {
                continue;
            }
            // (the outer part goes; beside the page's edge may lie something too)
            const double x0 = s.left ? -1e9 : page->getWidth() - s.added;
            const double x1 = s.left ? s.added : 1e9;
            if (!takenIn(*page, x0, x1, nullptr).empty()) {
                continue;
            }
        }
        setSpace(session, page, s.left, s.before);
    }
}

/// The topmost layer of the page itself (no note, not its Markdown layer); nullptr: none
Layer* pageLayer(const XojPage& page) {
    const auto layers = page.getLayersView();
    for (auto it = layers.rbegin(); it != layers.rend(); ++it) {
        if (!sticky::isNoteName((*it)->hasName() ? (*it)->getName() : "") &&
            !((*it)->hasName() && xoj::markdown::isMarkdownLayerName((*it)->getName()))) {
            return const_cast<Layer*>(*it);
        }
    }
    return nullptr;
}

/// Strokes from one layer to another, as a step
void moveStrokes(DocumentSession& session, const PageRef& page, Layer* from, Layer* to,
                 const std::vector<Element*>& elements) {
    std::vector<std::pair<Element::Index, Element*>> order;
    {
        std::shared_lock lock(*session.getDocument());
        for (Element* e: elements) {
            order.emplace_back(from->indexOf(e), e);
        }
    }
    std::sort(order.begin(), order.end());
    std::vector<Element*> sorted;
    std::vector<Element::Index> indices;
    for (const auto& [index, e]: order) {
        sorted.push_back(e);
        indices.push_back(index);
    }
    run(session, std::make_unique<sticky::ContentMoveUndoAction>(page, std::move(sorted), from, std::move(indices), to,
                                                                 0, 0, tr("Comment")));
}

/// The strokes of a comment's own mark that are still as it made them (recolored by hand: the user's), by layer
std::map<Layer*, std::vector<Element*>> ownStrokes(const XojPage& page, const Card& card) {
    std::map<Layer*, std::vector<Element*>> out;
    for (const Layer* l: page.getLayersView()) {
        if (sticky::isNote(*l)) {
            continue;
        }
        for (const Element* e: l->getElementsView()) {
            const auto m = markOf(*e);
            if (m && m->own && m->id == card.id && rgbOf(e->getColor()) == rgbOf(card.color)) {
                out[const_cast<Layer*>(l)].push_back(const_cast<Element*>(e));
            }
        }
    }
    return out;
}

void setCard(DocumentSession& session, const PageRef& page, Layer& layer, const Card& card) {
    std::vector<DataUndoAction::Change> changes;
    {
        std::shared_lock lock(*session.getDocument());
        auto* paper = const_cast<Stroke*>(sticky::paperOf(layer));
        changes.push_back({paper, paper->getData(), withCard(paper->getData(), card)});
    }
    run(session, std::make_unique<DataUndoAction>(page, &layer, std::move(changes)));
}

PageRef pageAt(DocumentSession& session, size_t index) {
    std::shared_lock lock(*session.getDocument());
    return index < session.getDocument()->getPageCount() ? session.getDocument()->getPage(index) : nullptr;
}

/// The strokes under a comment's id that are not its own any more belong to nothing
void untie(DocumentSession& session, const PageRef& page, const std::string& id) {
    std::vector<DataUndoAction::Change> changes;
    {
        std::shared_lock lock(*session.getDocument());
        for (Stroke* s: strokesOf(*page, id)) {
            changes.push_back({s, s->getData(), withoutTie(s->getData())});
        }
    }
    if (!changes.empty()) {
        run(session, std::make_unique<DataUndoAction>(page, nullptr, std::move(changes)));
    }
}

/// `one` on each comment that is there, then the space nothing needs any more, page by page
template <typename One>
size_t onEach(DocumentSession& session, const std::vector<Ref>& refs, const std::string& name, const One& one) {
    UndoGathering gathering(session, name);
    size_t done = 0;
    std::map<size_t, std::pair<PageRef, std::vector<Space>>> freed;
    for (const Ref& ref: refs) {
        const PageRef page = pageAt(session, ref.page);
        if (!page) {
            continue;
        }
        Layer* layer = nullptr;
        std::optional<Card> card;
        {
            std::shared_lock lock(*session.getDocument());
            layer = cardById(*page, ref.id);
            card = layer ? cardOf(*layer) : std::nullopt;
        }
        if (!card || !one(page, *layer, *card)) {
            continue;
        }
        ++done;
        auto& [p, spaces] = freed[ref.page];
        p = page;
        if (card->space && std::find(spaces.begin(), spaces.end(), *card->space) == spaces.end()) {
            spaces.push_back(*card->space);
        }
    }
    for (const auto& [index, pageSpaces]: freed) {
        releaseSpace(session, pageSpaces.first, pageSpaces.second);
    }
    if (gathering.active()) {
        gathering.commit();
    }
    return done;
}

/// The lowest place something on a card reaches (its paper left out)
double contentBottom(const Layer& card) {
    double bottom = 0;
    const Stroke* paper = sticky::paperOf(card);
    for (const Element* e: card.getElementsView()) {
        if (e != paper) {
            const auto box = e->getBoundingBox();
            bottom = std::max(bottom, box.y + box.height);
        }
    }
    return bottom;
}
}  // namespace

std::optional<Card> cardOf(const Layer& layer) {
    const Stroke* paper = sticky::paperOf(layer);
    const auto tie = paper ? tieOf(paper->getData()) : std::nullopt;
    if (!tie) {
        return std::nullopt;
    }
    Card c;
    c.id = tie->value("id").toString().toStdString();
    bool ok = false;
    const uint32_t rgb = tie->value("color").toString().mid(1).toUInt(&ok, 16);
    c.color = Color(ok ? 0xff000000U | rgb : 0xff9aa0a6U);
    c.resolved = tie->value("resolved").toBool();
    if (const QJsonObject s = tie->value("space").toObject(); !s.isEmpty()) {
        c.space = Space{s.value("side").toString() == QLatin1String("left"), s.value("before").toDouble(),
                        s.value("added").toDouble()};
    }
    return c.id.empty() ? std::nullopt : std::optional(c);
}

bool isCard(const Layer& layer) { return cardOf(layer).has_value(); }

bool isResolved(const Layer& layer) {
    const auto c = cardOf(layer);
    return c && c->resolved;
}

std::optional<Mark> markOf(const Element& element) {
    if (element.getType() != ELEMENT_STROKE) {
        return std::nullopt;
    }
    const auto tie = tieOf(element.getData());
    if (!tie) {
        return std::nullopt;
    }
    return Mark{tie->value("id").toString().toStdString(), tie->value("own").toBool()};
}

std::string withoutTie(const std::string& data) {
    if (data.find(KEY) == std::string::npos) {
        return data;
    }
    QJsonObject all = QJsonDocument::fromJson(QByteArray::fromStdString(data)).object();
    all.remove(QLatin1String(KEY));
    return all.isEmpty() ? std::string() : QJsonDocument(all).toJson(QJsonDocument::Compact).toStdString();
}

void hideResolved(Document& doc) {
    for (size_t i = 0; i < doc.getPageCount(); ++i) {
        for (Layer* layer: doc.getPage(i)->getLayers()) {
            if (isResolved(*layer)) {
                layer->setVisible(false);
            }
        }
    }
}

bool sameMark(const QRectF& mark, uint32_t markColor, const QRectF& stroke, uint32_t strokeColor) {
    const double gap = std::max(stroke.height(), 6.0) + 2;
    return markColor == strokeColor && stroke.top() <= mark.bottom() + gap && stroke.bottom() >= mark.top() - gap;
}

Layer* cardById(const XojPage& page, const std::string& id) {
    for (const Layer* l: page.getLayersView()) {
        if (const auto c = cardOf(*l); c && c->id == id) {
            return const_cast<Layer*>(l);
        }
    }
    return nullptr;
}

std::vector<Stroke*> strokesOf(const XojPage& page, const std::string& id) {
    std::vector<Stroke*> out;
    for (const Layer* l: page.getLayersView()) {
        if (sticky::isNote(*l)) {
            continue;
        }
        for (const Element* e: l->getElementsView()) {
            if (const auto m = markOf(*e); m && m->id == id) {
                out.push_back(static_cast<Stroke*>(const_cast<Element*>(e)));
            }
        }
    }
    return out;
}

QRectF boxOf(const std::vector<Stroke*>& strokes) {
    QRectF box;
    for (const Stroke* s: strokes) {
        box |= rectOf(s->getBoundingBox());
    }
    return box;
}

std::optional<Hit> markAt(const XojPage& page, double x, double y, double reach) {
    if (sticky::noteAt(page, x, y)) {
        return std::nullopt;  // (a note lies over it)
    }
    const auto on = [&](const Stroke& s) {
        const auto box = s.getBoundingBox();
        if (x < box.x - reach || x > box.x + box.width + reach || y < box.y - reach || y > box.y + box.height + reach) {
            return false;
        }
        const double near = s.getWidth() / 2 + reach;
        const auto& points = s.getPointVector();
        for (size_t i = 0; i < points.size(); ++i) {
            const Point& a = points[i > 0 ? i - 1 : 0];
            const Point& b = points[i];
            const double dx = b.x - a.x;
            const double dy = b.y - a.y;
            const double len2 = dx * dx + dy * dy;
            const double t = len2 > 0 ? std::clamp(((x - a.x) * dx + (y - a.y) * dy) / len2, 0.0, 1.0) : 0;
            if (std::hypot(x - a.x - t * dx, y - a.y - t * dy) <= near) {
                return true;
            }
        }
        return false;
    };
    const auto layers = page.getLayersView();
    for (auto l = layers.rbegin(); l != layers.rend(); ++l) {
        if (!(*l)->isVisible() || sticky::isNote(**l)) {
            continue;
        }
        // The layer's marks, as the Annotations panel gathers them
        std::vector<Stroke*> run;
        QRectF box;
        bool hit = false;
        std::optional<std::vector<Stroke*>> found;
        std::string tied;
        std::string foundTie;
        const auto close = [&] {
            if (hit) {
                found = run;  // (the topmost: the last one)
                foundTie = tied;
            }
            run.clear();
            box = {};
            hit = false;
        };
        for (const Element* e: (*l)->getElementsView()) {
            if (e->getType() != ELEMENT_STROKE ||
                static_cast<const Stroke*>(e)->getToolType() != StrokeTool::HIGHLIGHTER) {
                continue;
            }
            auto* s = static_cast<Stroke*>(const_cast<Element*>(e));
            const auto m = markOf(*s);
            const std::string id = m ? m->id : std::string();
            const QRectF r = rectOf(s->getBoundingBox());
            if (!run.empty() &&
                (id != tied || !sameMark(box, rgbOf(run.back()->getColor()), r, rgbOf(s->getColor())))) {
                close();
            }
            tied = id;
            run.push_back(s);
            box |= r;
            hit = hit || on(*s);
        }
        close();
        if (found) {
            Hit out;
            out.strokes = std::move(*found);
            if (Layer* card = foundTie.empty() ? nullptr : cardById(page, foundTie); card && !isResolved(*card)) {
                out.card = card;
                out.strokes = strokesOf(page, foundTie);
            }
            return out;
        }
    }
    return std::nullopt;
}

Layer* create(DocumentSession& session, size_t pageIndex, const std::vector<Stroke*>& mark, bool own) {
    const PageRef page = pageAt(session, pageIndex);
    if (!page || mark.empty()) {
        return nullptr;
    }
    UndoGathering gathering(session, tr("Add comment"));
    Card card;
    card.id = QUuid::createUuid().toString(QUuid::WithoutBraces).left(8).toStdString();
    card.color = mark.front()->getColor();
    const Place place = placeFor(session, page, mark, 0, NEW_HEIGHT, nullptr);
    card.space = place.space;

    std::vector<DataUndoAction::Change> ties;
    for (Stroke* s: mark) {
        ties.push_back({s, s->getData(), withMark(s->getData(), {card.id, own})});
    }
    run(session, std::make_unique<DataUndoAction>(page, nullptr, std::move(ties)));

    sticky::Look look;
    look.rect = place.rect;
    look.color = PAPER;
    Layer* layer = sticky::makeNote(look);
    layer->getElements().front()->setData(withCard({}, card));
    timeline::stampNew(*layer->getElements().front());
    LayerController* layers = session.getLayerController();
    Layer::Index position = 0;
    {
        std::shared_lock lock(*session.getDocument());
        position = page->getLayerCount();
    }
    {
        sticky::NoteLayerChange change(*layer);
        layers->insertLayer(page, layer, position);
    }
    session.getUndoRedoHandler()->addUndoAction(
            sticky::insertUndo(layers, page, layer, position, tr("Add comment")));
    sticky::leaveNoteLayer(*session.getDocument(), page);
    if (gathering.active()) {
        gathering.commit();
    }
    return layer;
}

size_t resolve(DocumentSession& session, const std::vector<Ref>& refs, bool resolved) {
    const std::string name = !resolved ? tr("Reopen comment") : refs.size() > 1 ? tr("Resolve comments") : tr("Resolve comment");
    return onEach(session, refs, name, [&](const PageRef& page, Layer& layer, Card card) {
        if (card.resolved == resolved) {
            return false;
        }
        if (resolved) {
            std::map<Layer*, std::vector<Element*>> own;
            {
                std::shared_lock lock(*session.getDocument());
                own = ownStrokes(*page, card);
            }
            for (const auto& [from, strokes]: own) {
                moveStrokes(session, page, from, &layer, strokes);
            }
            card.resolved = true;
            setCard(session, page, layer, card);
            return true;
        }
        // Its own mark first (the card goes to it), then a place of its own
        std::vector<Element*> waiting;
        Layer* to = nullptr;
        std::optional<sticky::Look> look;
        {
            std::shared_lock lock(*session.getDocument());
            for (const Element* e: layer.getElementsView()) {
                if (const auto m = markOf(*e); m && m->id == card.id && m->own) {
                    waiting.push_back(const_cast<Element*>(e));
                }
            }
            to = pageLayer(*page);
            look = sticky::lookOf(layer);
        }
        if (!waiting.empty() && to) {
            moveStrokes(session, page, &layer, to, waiting);
        }
        std::vector<Stroke*> mark;
        {
            std::shared_lock lock(*session.getDocument());
            mark = strokesOf(*page, card.id);
        }
        const Place place = placeFor(session, page, mark, look->rect.y, look->rect.height, &layer);
        {
            std::shared_lock lock(*session.getDocument());
            look = sticky::lookOf(layer);  // (a left margin moved it)
        }
        sticky::Look there = *look;
        there.rect = place.rect;
        run(session, std::make_unique<sticky::NoteUndoAction>(page, &layer, *look, there, tr("Reopen comment")));
        card.resolved = false;
        card.space = place.space;
        setCard(session, page, layer, card);
        return true;
    });
}

size_t remove(DocumentSession& session, const std::vector<Ref>& refs) {
    const std::string name = refs.size() > 1 ? tr("Delete comments") : tr("Delete comment");
    return onEach(session, refs, name, [&](const PageRef& page, Layer& layer, const Card& card) {
        std::map<Layer*, std::vector<Element*>> own;
        if (!card.resolved) {
            std::shared_lock lock(*session.getDocument());
            own = ownStrokes(*page, card);
        }
        for (const auto& [from, strokes]: own) {
            // (taken along on the card: the two are gone, and come back, together)
            moveStrokes(session, page, from, &layer, strokes);
        }
        untie(session, page, card.id);
        LayerController* layers = session.getLayerController();
        Layer::Index id = 0;
        {
            std::shared_lock lock(*session.getDocument());
            id = sticky::layerIdOf(*page, &layer);
        }
        {
            sticky::NoteLayerChange change(layer);
            layers->removeLayer(page, &layer);
        }
        session.getUndoRedoHandler()->addUndoAction(
                sticky::removeUndo(layers, page, &layer, id - 1, tr("Delete comment")));
        sticky::leaveNoteLayer(*session.getDocument(), page);
        return true;
    });
}

bool grow(DocumentSession& session, const PageRef& page, Layer& card, double bottom) {
    std::optional<sticky::Look> look;
    double limit = 0;
    {
        std::shared_lock lock(*session.getDocument());
        look = sticky::lookOf(card);
        if (!look) {
            return false;
        }
        const auto& r = look->rect;
        limit = page->getHeight() - GAP;
        for (const auto& t: takenIn(*page, r.x, r.x + r.width, &card)) {
            if (t.y >= r.y + r.height - 0.01) {
                limit = std::min(limit, t.y - GAP);
            }
        }
    }
    const double height = std::min(bottom + sticky::TEXT_PADDING, limit) - look->rect.y;
    if (height <= look->rect.height + 0.01) {
        return false;
    }
    sticky::Look to = *look;
    to.rect.height = height;
    sticky::changeLook(*session.getDocument(), page, card, *look, to);
    return true;
}

void fit(DocumentSession& session, const PageRef& page, Layer& card, double heightBefore, bool shrink) {
    std::optional<sticky::Look> now;
    sticky::Look to;
    {
        std::shared_lock lock(*session.getDocument());
        now = sticky::lookOf(card);
        const auto tie = cardOf(card);
        if (!now || !tie) {
            return;
        }
        to = *now;
        const double needed = std::ceil(contentBottom(card) + sticky::TEXT_PADDING - now->rect.y);
        to.rect.height = std::max({needed, MIN_HEIGHT, shrink ? 0.0 : heightBefore});
        const auto taken = takenIn(*page, now->rect.x, now->rect.x + now->rect.width, &card);
        const auto y = freeY(taken, page->getHeight(), to.rect.height, now->rect.y);
        if (!shrink && to.rect.height <= heightBefore) {
            // (nothing more on it: it stays where it is, also where the user put it)
        } else if (y) {
            to.rect.y = *y;
        } else {
            to.rect.height = std::max(now->rect.height, MIN_HEIGHT);  // (no room for all of it: it goes on below)
        }
    }
    if (to != *now) {
        sticky::changeLook(*session.getDocument(), page, card, *now, to);
    }
    sticky::Look before = *now;
    before.rect.height = heightBefore;
    if (to != before) {
        session.getUndoRedoHandler()->addUndoAction(
                std::make_unique<sticky::NoteUndoAction>(page, &card, before, to, tr("Comment")));
    }
}

}  // namespace xqt::comments
