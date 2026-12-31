/*
 * xournal-qt: what may be written in a `calc` or `js` cell of a Markdown text (qt/docs/features/calc-cells.md, "Suggestions"):
 * the names defined above, the calculator's functions, constants and units, JavaScript's and the plots', and snippets. For the
 * page and for the source editor.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include <QString>

namespace xqt::cellsuggest {

struct Item {
    QString label;
    QString detail;
    QString kind;   ///< "function", "constant", "unit", "value", "snippet", "syntax", "parameter"
    QString apply;  ///< as source::insertSnippet takes it
};
struct Found {
    QString word;  ///< what is replaced: the end of what is before the cursor
    std::vector<Item> items;
};
/// For the cursor at this byte of a Markdown text, with what an on-screen keyboard is still writing there; nullopt: it is not in a cell.
/// `asked`: with the keys for it, also where no word was begun
std::optional<Found> at(const std::string& markdown, size_t cursor, const QString& composed, bool asked);

/// The snippets of `js` cells, for a test: each runs as it is
std::vector<Item> scriptSnippets();

}  // namespace xqt::cellsuggest
