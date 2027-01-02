/*
 * xournal-qt: a collection (qt/docs/features/collections.md): an ordinary document that cards are put into
 * (session/CollectedCard.h), one below the other, under a heading for the source they are from.
 *
 * A heading is two Markdown texts of the page's Markdown layer in one group: the source's title, and the file's name
 * below it, small and grey. Both say what they are in their data ({"xqt:collected": {"heading": true}}), which is how
 * tidyUp knows them from a text of the user's.
 *
 * What is on the pages already is never moved or covered: a new card goes below the lowest thing on the last page, ink
 * included, and tidyUp moves only cards and headings, around everything else. UI thread.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <memory>
#include <optional>

#include <QRectF>
#include <QString>

#include "CollectedCard.h"

class Document;

namespace xqt {
class DocumentSession;
}

namespace xqt::collected {

/// A page of a collection: A4, plain
inline constexpr double PAGE_WIDTH = 595.28, PAGE_HEIGHT = 841.89;
/// Its margins, and between cards (points)
inline constexpr double PAGE_MARGIN = 42;
inline constexpr double CARD_GAP = 12;
/// Above a heading that is not at the top of a page (in addition)
inline constexpr double HEADING_GAP = 10;

/// What goes into a collection
struct Item {
    Quote quote;                     ///< (its markdown empty: none)
    std::optional<Picture> picture;
    Source source;
    QString fileName;                ///< the source's file ("kalman.pdf"), below the heading
    Color bar{0xffU, 0xd0U, 0x00U};
};

/// A new, empty collection: one page
std::unique_ptr<Document> newCollection();

/// Where something was put
struct Put {
    size_t page = 0;
    QRectF rect;       ///< the (first) card, in page points
    size_t cards = 1;  ///< a quote higher than a page is cut into several
};
/// Put something into a collection: below the lowest thing on its last page, or on a new page; with a heading before
/// it where its source is not that of the last card. One undo step (within an UndoGathering: part of that).
std::optional<Put> append(DocumentSession& collection, const Item& item);

/// Whether a document has cards (Tidy up is offered)
bool hasCards(const Document& doc);
/// Stack the cards and headings again in reading order with even gaps, around everything else; pages that are empty
/// at the end afterwards go. One undo step. False: there was nothing to do.
bool tidyUp(DocumentSession& collection);

}  // namespace xqt::collected
