/*
 * xournal-qt: selecting the text a Markdown box shows, to read and copy it (a .md or .txt while read only;
 * qt/docs/features/zen.md, "Selecting text with the mouse").
 *
 * The selection is of the text as it is drawn, not of its source: a place is a byte in the text of one of the layout's
 * items. (Writing selects in the source: MarkdownEditor.) What is copied is what is read: no marks, the list markers in
 * front of their items, the cells of a table row with a tab between them, a formula as its TeX.
 *
 * Coordinates are the page's, as in MdBox.h. Call under the document's lock.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <compare>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "MdLayout.h"

class Text;

namespace xqt::md {

/// A place in the text a box shows: an item of its layout (Layout::items) and a byte of the item's Pango text.
struct TextPlace {
    size_t item = 0;
    int index = 0;
    auto operator<=>(const TextPlace&) const = default;
};
using TextRange = std::pair<TextPlace, TextPlace>;

/// The place between two characters that is nearest to a point (nothing: the box shows no text).
std::optional<TextPlace> placeNear(const Text& text, double x, double y);
/// The word at a point, or its whole line as drawn. A formula, or a character that is in no word, is one alone; on the
/// space between two words it is the next one. Nothing when the point is not on text (or on a picture).
std::optional<TextRange> wordAt(const Text& text, double x, double y, bool wholeLine);
/// All the text of a box (nothing: it shows none).
std::optional<TextRange> allOf(const Text& text);
/// Where a range is drawn: a rectangle per line of each text it is in.
std::vector<Rect> placeRects(const Text& text, const TextRange& range);
/// The text of a range, as it is copied. `markers`: list markers go in front of the items whose start is in it (not for
/// a part of one text alone). `continues`: the page goes on from the one before, so what it repeats from there (the
/// header of a table) is left out.
std::string copiedText(const Text& text, const TextRange& range, bool markers, bool continues);
/// Whether a range is in one text alone (a paragraph, a list item, a cell).
inline bool inOneText(const TextRange& range) { return range.first.item == range.second.item; }
/// What goes between the text of a page and the text of the next one, given their sources: nothing or a space inside a
/// paragraph, a line break inside a list, a table, code or a plain text, else an empty line.
std::string betweenPages(std::string_view source, std::string_view next);

}  // namespace xqt::md
