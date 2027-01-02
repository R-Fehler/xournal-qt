/*
 * xournal-qt: the cards of a collection (qt/docs/features/collections.md).
 *
 * A card is a sticky note (session/StickyNote.h) that holds something taken from a document: white paper with a bar in
 * the highlight's color, the quote (the note's Markdown text) in its left two thirds, the rest free for the pen, and at
 * the bottom a footer that names the source and is the link to it. A card with a picture has it between the two. What
 * makes it a card is element data (Element::getData, the attribute xqt-data) under a key no plugin id can be:
 * {"xqt:collected": {"color"}} on the paper, {"xqt:collected": {"footer": true}} on the footer, which is an inline
 * Markdown text (session/InlineMarkdown.h), {"xqt:collected": {"picture": true}} on the picture.
 * The source is only in the footer's link, so what keeps links right (renaming, pasting elsewhere) keeps it right too.
 *
 * The footer stays at the bottom, the picture above it, and the quote in its part when the card's size changes
 * (sticky::applyLook calls layOut). Xournal++ shows the card as a layer with a rectangle and two texts.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <optional>
#include <string>
#include <vector>

#include <QString>

#include "model/PageRef.h"
#include "undo/UndoAction.h"
#include "util/Color.h"
#include "util/Rectangle.h"

#include "DocumentLink.h"

class Element;
class Layer;
class Text;

namespace xqt {
class DocumentSession;
}

namespace xqt::collected {

inline constexpr const char* KEY = "xqt:collected";

/// The paper of a new card
inline constexpr Color PAPER{0xffU, 0xffU, 0xffU};
/// The bar at a card's left edge (points)
inline constexpr double BAR_WIDTH = 3;
/// The part of a card's width its quote and footer take; the rest is free for the pen
inline constexpr double TEXT_SHARE = 2.0 / 3.0;
/// The footer: its text (points), its color, and the space above it (points)
inline constexpr double FOOTER_SIZE = 7;
/// A longer title is cut in the footer
inline constexpr int FOOTER_TITLE_CHARS = 70;
inline constexpr Color FOOTER_COLOR{0x6bU, 0x6bU, 0x6bU};
inline constexpr double FOOTER_GAP = 6;
/// Between a text on a card and the picture below it (points)
inline constexpr double PICTURE_GAP = 6;
/// The narrowest card (points)
inline constexpr double MIN_WIDTH = 120;

/// What a card's paper says
struct Card {
    Color color{};  ///< the bar's
};
std::optional<Card> cardOf(const Layer& layer);
bool isCard(const Layer& layer);
/// Whether a text is a card's footer
bool isFooter(const Element& element);
/// The card's footer (nullptr: none). Call under the document's lock.
Text* footerOf(const Layer& layer);
/// The card's picture (nullptr: none). Call under the document's lock.
Element* pictureOf(const Layer& layer);

/// Where something was taken from
struct Source {
    QString title;                    ///< "Kalman lecture"
    QString place;                    ///< "p. 12" (empty: none)
    std::optional<links::Link> link;  ///< to the exact place, its path as the collection writes it (none: no file yet)
};
/// The Markdown of a footer: `[Kalman lecture · p. 12](../Lectures/kalman.pdf#page=12…)`
std::string footerText(const Source& source);

/// What is taken: a text, and how it is written
struct Quote {
    std::string markdown;
    std::string family = "Sans";
    double size = 10;  ///< points
};
/// ... or a picture, of this size on its page
struct Picture {
    std::string png;
    double width = 0, height = 0;  ///< points
};
/// Plain text as Markdown shows it letter by letter, its lines flowing together (a quote)
std::string plainAsMarkdown(const QString& text);
/// A new card (not on a page yet) with its top left at `x`, `y`, as wide as said and as high as its content. A picture
/// keeps its size, or is made smaller to fit the card's text width and `maxHeight` (the card's; 0: any).
Layer* make(double x, double y, double width, const Quote& quote, const Source& source, Color bar,
            const std::optional<Picture>& picture = std::nullopt, double maxHeight = 0);

/// How high the quote may be on a card of this width and height (a card without a picture)
double quoteRoom(const Quote& quote, const Source& source, double width, double height);
/// A quote cut into parts that are no higher than `room` on a card of this width, between words
std::vector<std::string> parts(const Quote& quote, double width, double room);

/// What a card says as Markdown, for a text or another app: the quote, and below it the source's link.
/// `picture`: what stands for the picture ("": nothing).
std::string markdownOf(const Layer& card, const std::string& picture = {});
/// The same for another app: the link with its path written as a file:// address
std::string markdownForApps(const Layer& card);

/// How wide the quote is laid out on a card of this width
double textWidth(double cardWidth);
/// How high a card of this width must be for its quote, its pictures and its footer (what is written on it with the
/// pen does not count). Call under the document's lock.
double heightFor(const Layer& card, double width);
/// Put the footer at the bottom of the card's paper, the picture above it, and give the footer its width (after the paper changed its size; the
/// caller holds the document's lock).
void layOut(Layer& card, const xoj::util::Rectangle<double>& paper);

/// While a card's quote is written: make the card higher so that a quote reaching down to `bottom` (page coordinates)
/// and the footer fit, as far as the page goes. Not an undo step. True if it changed.
bool grow(DocumentSession& session, const PageRef& page, Layer& card, double bottom);
/// The quote was written (the card had this height before, and was `tight`: no higher than its content): as high as
/// its content, lower than before only if it was tight; moved up where the page ends. The step to undo it (nullptr: it is
/// as it was before the writing), for the caller to add to the writing's.
UndoActionPtr fit(DocumentSession& session, const PageRef& page, Layer& card, double heightBefore, bool tight);

}  // namespace xqt::collected
