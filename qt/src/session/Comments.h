/*
 * xournal-qt: comments on marked text and areas (qt/docs/features/comments.md).
 *
 * A comment is a sticky note (session/StickyNote.h: a layer whose first element is its paper) tied to a mark: strokes
 * of the highlighter. The tie is element data (Element::getData, the attribute xqt-data) under a key no plugin id can
 * be: on the paper {"xqt:comment": {"id", "color", "resolved", "space"}}, on each stroke of the mark {"id", "own"}. Ids
 * are looked up within a page, so a duplicated page works. Xournal++ shows the note and the mark and drops the tie
 * when it saves.
 *
 *  - The card lies in the page's space for notes at the mark's height (qt/docs/features/note-space.md); the space is
 *    added for it where there is none, and goes again with the last comment there if nothing else lies in it.
 *  - A mark made together with its comment is the comment's own: it goes with it. One made before stays.
 *  - A resolved comment is not shown (its layer is hidden; its own mark waits in that layer).
 *
 * Every operation is one undo step (UndoGathering; within another gathering, a part of that one). UI thread.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <QRectF>

#include "model/PageRef.h"
#include "util/Color.h"

class Document;
class Element;
class Layer;
class Stroke;
class XojPage;

namespace xqt {
class DocumentSession;
}

namespace xqt::comments {

inline constexpr const char* KEY = "xqt:comment";

/// The paper of a card
inline constexpr Color PAPER{0xffU, 0xffU, 0xffU};
/// The bar at a card's left edge, in its mark's color (points)
inline constexpr double BAR_WIDTH = 2;
/// Between a card and the edges of its margin, and between cards (points)
inline constexpr double GAP = 8;
/// The narrowest margin a card goes into as it is; a narrower one is made wider (the card's width, points)
inline constexpr double MIN_CARD_WIDTH = 90;
/// A new card, before anything is written on it (points)
inline constexpr double NEW_HEIGHT = 60;
/// The lowest card (points)
inline constexpr double MIN_HEIGHT = 34;
/// A card may lie this far above or below its mark before the other margin is tried (points)
inline constexpr double REACH = 72;
/// The biggest text of a new comment (points)
inline constexpr double TEXT_SIZE = 6.5;

/// The space for notes added for comments on one side of a page
struct Space {
    bool left = false;
    double before = 0;  ///< what the side had
    double added = 0;
    bool operator==(const Space&) const = default;
};
/// What a card's paper says
struct Card {
    std::string id;
    Color color{};  ///< its mark's
    bool resolved = false;
    std::optional<Space> space;
};
/// What a stroke of a mark says
struct Mark {
    std::string id;
    bool own = false;  ///< made for the comment: it goes with it
};

std::optional<Card> cardOf(const Layer& layer);
/// The layer is a comment's card (open or resolved)
bool isCard(const Layer& layer);
bool isResolved(const Layer& layer);
std::optional<Mark> markOf(const Element& element);
/// Element data without the tie (a pasted stroke belongs to no comment)
std::string withoutTie(const std::string& data);
/// The layers of resolved comments are hidden (after a document was read: the file does not say what is hidden)
void hideResolved(Document& doc);

/// Highlighter strokes made one after another, in one color, on the same or the next lines are one mark: whether a
/// stroke (its box and color) belongs to what was marked before it.
bool sameMark(const QRectF& mark, uint32_t markColor, const QRectF& stroke, uint32_t strokeColor);

/// The card of an id on a page (nullptr: none). Call under the document's lock, as the next ones.
Layer* cardById(const XojPage& page, const std::string& id);
/// The strokes tied to an id on the page's layers (not those waiting on a resolved card)
std::vector<Stroke*> strokesOf(const XojPage& page, const std::string& id);
QRectF boxOf(const std::vector<Stroke*>& strokes);
/// The mark at a point (page coordinates; `reach`: how far beside it still counts)
struct Hit {
    std::vector<Stroke*> strokes;
    Layer* card = nullptr;  ///< its open comment
};
std::optional<Hit> markAt(const XojPage& page, double x, double y, double reach);

/// A new comment on these strokes: its card (empty), nullptr if there is no such page.
Layer* create(DocumentSession& session, size_t page, const std::vector<Stroke*>& mark, bool own);

struct Ref {
    size_t page = 0;
    std::string id;
    bool operator==(const Ref&) const = default;
};
/// Resolve comments, or open them again. Returns how many changed.
size_t resolve(DocumentSession& session, const std::vector<Ref>& refs, bool resolved);
/// Delete comments, open or resolved. Returns how many.
size_t remove(DocumentSession& session, const std::vector<Ref>& refs);

/// While a card is written on: make it higher so that `bottom` (page coordinates) and what is on it fit, as far as
/// there is room below it. Not an undo step. True if it changed.
bool grow(DocumentSession& session, const PageRef& page, Layer& card, double bottom);
/// The card was written on (it had this height before): as high as its content (`shrink`: also lower than it is), and
/// moved to a free place at its mark if it does not fit where it is. One undo step, if the card changed.
void fit(DocumentSession& session, const PageRef& page, Layer& card, double heightBefore, bool shrink);

}  // namespace xqt::comments
