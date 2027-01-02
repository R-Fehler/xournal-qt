#include "Collection.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <set>
#include <shared_mutex>
#include <vector>

#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>

#include "control/layer/LayerController.h"
#include "model/Document.h"
#include "model/Font.h"
#include "model/Layer.h"
#include "model/MarkdownText.h"
#include "model/PageType.h"
#include "model/Text.h"
#include "model/XojPage.h"
#include "undo/InsertUndoAction.h"
#include "undo/UndoRedoHandler.h"
#include "util/Range.h"

#include "Comments.h"
#include "DetachedDocument.h"
#include "DocumentSession.h"
#include "ElementGroups.h"
#include "ElementTimes.h"
#include "MdBox.h"
#include "SequenceUndoAction.h"
#include "StickyNote.h"

using xoj::util::Rectangle;

namespace xqt::collected {

namespace {
std::string tr(const char* text) { return QCoreApplication::translate("Collection", text).toStdString(); }

constexpr double TITLE_SIZE = 10;
/// Between what is on a page and what is put beside it (points)
constexpr double CLEARANCE = 6;
/// The narrowest page cards are put on
constexpr double MIN_PAGE_WIDTH = MIN_WIDTH + 2 * PAGE_MARGIN;

bool isHeading(const Element& e) {
    if (e.getType() != ELEMENT_TEXT || e.getData().find(KEY) == std::string::npos) {
        return false;
    }
    return QJsonDocument::fromJson(QByteArray::fromStdString(e.getData()))
            .object()
            .value(QLatin1String(KEY))
            .toObject()
            .value("heading")
            .toBool();
}

/// Cards go onto it: a page of one's own paper, not one of a PDF
bool takesCards(const XojPage& page) {
    const auto type = page.getBackgroundType();
    return !type.isPdfPage() && !type.isImagePage() && page.getWidth() >= MIN_PAGE_WIDTH &&
           page.getHeight() >= 2 * PAGE_MARGIN + sticky::MIN_SIDE;
}

Rectangle<double> boxOf(const Element& e) {
    if (e.getType() == ELEMENT_TEXT && static_cast<const Text&>(e).isMarkdown()) {
        return md::boxRect(static_cast<const Text&>(e));
    }
    return e.getBoundingBox();
}

/// Everything on a page, each where it is (a note whole); `skip`: not these
std::vector<Rectangle<double>> thingsOn(const XojPage& page, const std::set<const void*>& skip = {}) {
    std::vector<Rectangle<double>> out;
    for (const Layer* layer: page.getLayersView()) {
        if (skip.count(layer) || comments::isResolved(*layer)) {
            continue;
        }
        if (const auto look = sticky::lookOf(*layer)) {
            out.push_back(look->rect);
            continue;
        }
        for (const Element* e: layer->getElementsView()) {
            if (!skip.count(e)) {
                out.push_back(boxOf(*e));
            }
        }
    }
    return out;
}

/// The lowest card of the last page that has one (nullptr: none)
const Layer* lastCard(const Document& doc) {
    for (size_t p = doc.getPageCount(); p-- > 0;) {
        const Layer* last = nullptr;
        double bottom = 0;
        for (const Layer* layer: doc.getPage(p)->getLayersView()) {
            if (!isCard(*layer)) {
                continue;
            }
            const auto r = sticky::lookOf(*layer)->rect;
            if (!last || r.y + r.height > bottom) {
                last = layer;
                bottom = r.y + r.height;
            }
        }
        if (last) {
            return last;
        }
    }
    return nullptr;
}

/// Whether a card is from this source: the same file, else (without a link) the same title
bool isFrom(const Layer& card, const Source& source) {
    const Text* footer = footerOf(card);
    if (!footer) {
        return false;
    }
    for (const md::LinkHit& hit: md::linkBoxes(*footer)) {
        if (const auto link = links::parse(QString::fromStdString(hit.target))) {
            return source.link && link->path == source.link->path;
        }
    }
    Source plain = source;
    plain.link.reset();
    plain.place.clear();
    const std::string title = footerText(plain);
    return !source.link && footer->getText().compare(0, title.size(), title) == 0;
}

PageRef newPage() {
    auto page = std::make_shared<XojPage>(PAGE_WIDTH, PAGE_HEIGHT);
    page->setBackgroundType(PageType(PageTypeFormat::Plain));
    page->setBackgroundColor(Color(0xffU, 0xffU, 0xffU));
    return page;
}

PageRef addPage(DocumentSession& session) {
    PageRef page = newPage();
    size_t count = 0;
    {
        std::shared_lock lock(*session.getDocument());
        count = session.getDocument()->getPageCount();
    }
    session.insertPages({page}, count);
    return page;
}

/// The page's Markdown layer, made if there is none (at the bottom; the selected layer stays selected)
Layer* markdownLayerOf(DocumentSession& session, const PageRef& page) {
    Document* doc = session.getDocument();
    Layer::Index selected = 0;
    {
        std::shared_lock lock(*doc);
        if (Layer* layer = md::markdownLayer(page)) {
            return layer;
        }
        selected = page->getSelectedLayerId();
    }
    auto* layer = new Layer();
    layer->setName(std::string(xoj::markdown::LAYER_NAME));
    session.getLayerController()->insertLayer(page, layer, 0);  // (locks the document)
    std::unique_lock lock(*doc);
    page->setSelectedLayerId(selected > 0 ? selected + 1 : 0);
    return layer;
}

struct Heading {
    std::vector<std::unique_ptr<Text>> texts;
    double height = 0;
};
Heading makeHeading(const Item& item, double width) {
    Heading h;
    const std::string mark = QJsonDocument(QJsonObject{{QLatin1String(KEY), QJsonObject{{"heading", true}}}})
                                     .toJson(QJsonDocument::Compact)
                                     .toStdString();
    const auto add = [&](const std::string& content, double size, Color color) {
        if (content.empty()) {
            return;
        }
        auto text = std::make_unique<Text>();
        text->setFont(XojFont(item.quote.family, size));
        text->setColor(color);
        text->setText(content);
        text->setWrap(width);
        text->setData(mark);
        text->move(0, h.height);
        timeline::stampNew(*text);
        md::Style style = md::styleOf(*text);
        h.height += std::max(md::cachedLayout(content, style).height, size * 1.25);
        h.texts.push_back(std::move(text));
    };
    const std::string title = plainAsMarkdown(item.source.title);
    add(title.empty() ? std::string() : "# " + title, TITLE_SIZE, Color(0, 0, 0));
    add(plainAsMarkdown(item.fileName), FOOTER_SIZE, FOOTER_COLOR);
    return h;
}

void addHeading(DocumentSession& session, const PageRef& page, Heading heading, double x, double y) {
    Layer* layer = markdownLayerOf(session, page);
    Document* doc = session.getDocument();
    std::vector<const Element*> added;
    {
        std::unique_lock lock(*doc);
        const groups::Id group = heading.texts.size() > 1 ? groups::fresh(*doc) : 0;
        for (auto& text: heading.texts) {
            text->move(x, y);
            text->setGroup(group);
            added.push_back(text.get());
            layer->addElement(std::move(text));
        }
    }
    for (const Element* e: added) {
        session.getUndoRedoHandler()->addUndoAction(std::make_unique<InsertUndoAction>(page, layer, e));
    }
    page->fireElementsChanged(added);
}

void addCard(DocumentSession& session, const PageRef& page, Layer* card) {
    LayerController* layers = session.getLayerController();
    timeline::stampNew(*card->getElements().front());
    Layer::Index position = 0;
    {
        std::shared_lock lock(*session.getDocument());
        position = page->getLayerCount();
    }
    {
        sticky::NoteLayerChange change(*card);
        layers->insertLayer(page, card, position);
    }
    session.getUndoRedoHandler()->addUndoAction(sticky::insertUndo(layers, page, card, position, tr("Collect")));
    sticky::leaveNoteLayer(*session.getDocument(), page);
}

size_t indexOf(DocumentSession& session, const PageRef& page) {
    std::shared_lock lock(*session.getDocument());
    return session.getDocument()->indexOf(page);
}
}  // namespace

std::unique_ptr<Document> newCollection() {
    auto doc = newDetachedDocument();
    doc->addPage(newPage());
    return doc;
}

std::optional<Put> append(DocumentSession& session, const Item& item) {
    if (item.quote.markdown.empty() && !item.picture) {
        return std::nullopt;
    }
    UndoGathering gathering(session, tr("Collect"));
    Document* doc = session.getDocument();
    PageRef page;
    double y = PAGE_MARGIN;
    bool empty = true;
    bool headed = false;
    {
        std::shared_lock lock(*doc);
        const Layer* last = lastCard(*doc);
        headed = last && isFrom(*last, item.source);
        if (doc->getPageCount() > 0) {
            page = doc->getPage(doc->getPageCount() - 1);
        }
        if (page && !takesCards(*page)) {
            page = nullptr;
        }
        if (page) {
            for (const auto& r: thingsOn(*page)) {
                y = std::max(y, r.y + r.height + CARD_GAP);
                empty = false;
            }
        }
    }
    const auto nextPage = [&] {
        page = addPage(session);
        y = PAGE_MARGIN;
        empty = true;
    };
    if (!page) {
        nextPage();
    }
    const double x = PAGE_MARGIN;
    double width = page->getWidth() - 2 * PAGE_MARGIN;
    double end = page->getHeight() - PAGE_MARGIN;

    Heading heading;
    if (!headed) {
        heading = makeHeading(item, width);
    }
    const double above = heading.texts.empty() ? 0 : heading.height + CARD_GAP;
    // What a page has room for (below the heading)
    const double most = end - PAGE_MARGIN - above;
    std::vector<std::string> quotes;
    std::unique_ptr<Layer> card(make(x, 0, width, item.quote, item.source, item.bar, item.picture, most));
    if (sticky::lookOf(*card)->rect.height > most && !item.picture) {
        quotes = parts(item.quote, width, quoteRoom(item.quote, item.source, width, most));
    }
    if (quotes.size() < 2) {
        quotes.assign(1, item.quote.markdown);
    }
    Put put;
    put.cards = quotes.size();
    for (size_t i = 0; i < quotes.size(); ++i) {
        if (quotes.size() > 1) {
            Quote part = item.quote;
            part.markdown = quotes[i];
            card.reset(make(x, 0, width, part, item.source, item.bar));
        }
        const double before = i == 0 && !heading.texts.empty() ? above + (empty ? 0 : HEADING_GAP) : 0;
        if (!empty && y + before + sticky::lookOf(*card)->rect.height > end) {
            nextPage();
            const double wide = page->getWidth() - 2 * PAGE_MARGIN;
            if (std::abs(wide - width) > 0.5) {
                // (the page before had another size: made again for this one)
                width = wide;
                end = page->getHeight() - PAGE_MARGIN;
                Quote part = item.quote;
                part.markdown = quotes[i];
                card.reset(make(x, 0, width, part, item.source, item.bar, item.picture, end - PAGE_MARGIN - above));
                if (i == 0 && !heading.texts.empty()) {
                    heading = makeHeading(item, width);
                }
            }
            end = page->getHeight() - PAGE_MARGIN;
        }
        if (i == 0 && !heading.texts.empty()) {
            y += empty ? 0 : HEADING_GAP;
            const double h = heading.height;
            addHeading(session, page, std::move(heading), x, y);
            y += h + CARD_GAP;
        }
        const sticky::Look from = *sticky::lookOf(*card);
        sticky::Look to = from;
        to.rect.y = y;
        sticky::applyLook(*card, from, to);
        addCard(session, page, card.release());
        if (i == 0) {
            put.page = indexOf(session, page);
            put.rect = QRectF(to.rect.x, to.rect.y, to.rect.width, to.rect.height);
        }
        y = to.rect.y + to.rect.height + CARD_GAP;
        empty = false;
    }
    if (gathering.active()) {
        gathering.commit();
    }
    return put;
}

// --- Tidy up -----------------------------------------------------------------------------------------------------

namespace {
/// The texts of a heading moved on their page, or to another one
class HeadingMoveUndoAction final: public UndoAction {
public:
    HeadingMoveUndoAction(std::vector<Element*> texts, PageRef from, Layer* fromLayer, PageRef to, Layer* toLayer,
                          double dx, double dy):
            UndoAction("CollectionHeadingMoveUndoAction"),
            texts(std::move(texts)),
            from(std::move(from)),
            to(std::move(to)),
            fromLayer(fromLayer),
            toLayer(toLayer),
            dx(dx),
            dy(dy) {
        this->page = this->to;
    }
    bool undo(Control* control) override {
        move(*control->getDocument(), to, toLayer, from, fromLayer, -dx, -dy);
        this->undone = true;
        return true;
    }
    bool redo(Control* control) override {
        move(*control->getDocument(), from, fromLayer, to, toLayer, dx, dy);
        this->undone = false;
        return true;
    }
    std::vector<PageRef> getPages() override {
        return from == to ? std::vector<PageRef>{to} : std::vector<PageRef>{from, to};
    }
    std::string getText() override { return tr("Tidy up"); }

private:
    void move(Document& doc, const PageRef& source, Layer* out, const PageRef& target, Layer* in, double x, double y) {
        Range old, now;
        {
            std::unique_lock lock(doc);
            for (Element* e: texts) {
                old = old.unite(Range(boxOf(*e)));
                if (out != in) {
                    auto owned = out->removeElement(e).e;
                    owned->move(x, y);
                    in->addElement(std::move(owned));
                } else {
                    e->move(x, y);
                }
                now = now.unite(Range(boxOf(*e)));
            }
        }
        if (source == target) {
            old = old.unite(now);
        } else {
            now.addPadding(2);
            target->fireRangeChanged(now);
        }
        old.addPadding(2);
        source->fireRangeChanged(old);
    }
    std::vector<Element*> texts;
    PageRef from, to;
    Layer* fromLayer;
    Layer* toLayer;
    double dx, dy;
};

/// A card, or a heading (its texts)
struct Piece {
    PageRef page;
    Layer* layer = nullptr;       ///< the card, or the layer the heading's texts are in
    std::vector<Element*> texts;  ///< (empty: a card)
    Rectangle<double> rect;
    bool card() const { return texts.empty(); }
};

/// The pieces of a page, from top to bottom
std::vector<Piece> piecesOn(const PageRef& page) {
    std::vector<Piece> out;
    std::map<groups::Id, size_t> heads;
    for (Layer* layer: page->getLayers()) {
        if (isCard(*layer)) {
            out.push_back({page, layer, {}, sticky::lookOf(*layer)->rect});
            continue;
        }
        if (sticky::isNote(*layer)) {
            continue;
        }
        for (const Element* e: layer->getElementsView()) {
            if (!isHeading(*e)) {
                continue;
            }
            auto* text = const_cast<Element*>(e);
            const auto box = boxOf(*e);
            if (const auto it = heads.find(e->getGroup()); e->getGroup() != 0 && it != heads.end()) {
                out[it->second].texts.push_back(text);
                out[it->second].rect.unite(box);
                continue;
            }
            if (e->getGroup() != 0) {
                heads[e->getGroup()] = out.size();
            }
            out.push_back({page, layer, {text}, box});
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const Piece& a, const Piece& b) {
        // (beside each other: from left to right)
        const double over = std::min(a.rect.y + a.rect.height, b.rect.y + b.rect.height) - std::max(a.rect.y, b.rect.y);
        const bool beside = over > 0.5 * std::min(a.rect.height, b.rect.height) &&
                            (a.rect.x + a.rect.width <= b.rect.x + 1 || b.rect.x + b.rect.width <= a.rect.x + 1);
        return beside ? a.rect.x < b.rect.x : a.rect.y < b.rect.y;
    });
    return out;
}

bool emptyPage(const XojPage& page) {
    const auto layers = page.getLayersView();
    return std::all_of(layers.begin(), layers.end(), [](const Layer* l) {
        const auto elements = l->getElementsView();
        return elements.begin() == elements.end();
    });
}
}  // namespace

bool hasCards(const Document& doc) { return lastCard(doc) != nullptr; }

bool tidyUp(DocumentSession& session) {
    Document* doc = session.getDocument();
    std::vector<Piece> pieces;
    std::vector<PageRef> pages;  // those the pieces go onto
    std::map<const XojPage*, std::vector<Rectangle<double>>> others;
    {
        std::shared_lock lock(*doc);
        for (size_t p = 0; p < doc->getPageCount(); ++p) {
            const PageRef page = doc->getPage(p);
            auto here = piecesOn(page);
            if (takesCards(*page) && (!here.empty() || !pages.empty())) {
                pages.push_back(page);
                std::set<const void*> skip;
                for (const Piece& piece: here) {
                    if (piece.card()) {
                        skip.insert(piece.layer);
                    }
                    skip.insert(piece.texts.begin(), piece.texts.end());
                }
                others[page.get()] = thingsOn(*page, skip);
            }
            pieces.insert(pieces.end(), std::make_move_iterator(here.begin()), std::make_move_iterator(here.end()));
        }
    }
    if (pieces.empty()) {
        return false;
    }
    UndoGathering gathering(session, tr("Tidy up"));
    std::set<const XojPage*> left;  // (pages something was on)
    size_t at = 0;
    double y = PAGE_MARGIN;
    bool changed = false;
    LayerController* layers = session.getLayerController();
    for (size_t i = 0; i < pieces.size(); ++i) {
        const Piece& piece = pieces[i];
        // A heading goes along with the card below it
        const bool heads = !piece.card() && i + 1 < pieces.size() && pieces[i + 1].card();
        const double need = piece.rect.height + (heads ? CARD_GAP + pieces[i + 1].rect.height : 0);
        for (bool found = false; !found;) {
            if (at >= pages.size()) {
                pages.push_back(addPage(session));
                others[pages.back().get()] = {};
                changed = true;
            }
            const XojPage& page = *pages[at];
            double top = y + (!piece.card() && y > PAGE_MARGIN ? HEADING_GAP : 0);
            for (bool moved = true; moved;) {
                moved = false;
                for (const auto& r: others[&page]) {
                    if (r.y < top + need + CLEARANCE && r.y + r.height > top - CLEARANCE &&
                        r.x < PAGE_MARGIN + piece.rect.width + CLEARANCE && r.x + r.width > PAGE_MARGIN - CLEARANCE) {
                        const double below = r.y + r.height + CARD_GAP;
                        if (below > top + 0.01) {
                            top = below;
                            moved = true;
                        }
                    }
                }
            }
            // (higher than a page: on a page where nothing else is)
            found = top + need <= page.getHeight() - PAGE_MARGIN + 0.01 ||
                    (others[&page].empty() && y <= PAGE_MARGIN);
            if (found) {
                y = top;
            } else {
                ++at;
                y = PAGE_MARGIN;
            }
        }
        const PageRef page = pages[at];
        const double dx = PAGE_MARGIN - piece.rect.x, dy = y - piece.rect.y;
        y += piece.rect.height + CARD_GAP;
        left.insert(piece.page.get());
        if (page == piece.page && std::abs(dx) < 0.01 && std::abs(dy) < 0.01) {
            continue;
        }
        changed = true;
        if (!piece.card()) {
            Layer* to = page == piece.page ? piece.layer : markdownLayerOf(session, page);
            auto step = std::make_unique<HeadingMoveUndoAction>(piece.texts, piece.page, piece.layer, page, to, dx, dy);
            step->redo(&session);
            session.getUndoRedoHandler()->addUndoAction(std::move(step));
            continue;
        }
        const sticky::Look from = *sticky::lookOf(*piece.layer);
        sticky::Look to = from;
        to.rect.x += dx;
        to.rect.y += dy;
        if (page == piece.page) {
            sticky::changeLook(*doc, page, *piece.layer, from, to);
            session.getUndoRedoHandler()->addUndoAction(
                    std::make_unique<sticky::NoteUndoAction>(page, piece.layer, from, to, tr("Tidy up")));
            continue;
        }
        sticky::NotePageUndoAction::Place source{piece.page, 0, from}, target{page, 0, to};
        {
            std::shared_lock lock(*doc);
            source.position = sticky::layerIdOf(*piece.page, piece.layer) - 1;
            target.position = page->getLayerCount();
        }
        sticky::NotePageUndoAction::move(layers, *doc, piece.layer, source, target);
        session.getUndoRedoHandler()->addUndoAction(
                std::make_unique<sticky::NotePageUndoAction>(layers, piece.layer, source, target, tr("Tidy up")));
    }
    if (!changed) {
        return false;  // (nothing gathered)
    }
    // Pages at the end that were emptied now
    std::vector<size_t> gone;
    {
        std::shared_lock lock(*doc);
        for (size_t p = doc->getPageCount(); p-- > 1;) {
            const PageRef page = doc->getPage(p);
            if (!left.count(page.get()) || !emptyPage(*page)) {
                break;
            }
            gone.push_back(p);
        }
    }
    session.deletePages(gone);
    if (gathering.active()) {
        gathering.commit();
    }
    return true;
}

}  // namespace xqt::collected
