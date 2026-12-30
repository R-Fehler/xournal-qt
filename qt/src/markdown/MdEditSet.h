/*
 * xournal-qt: changes of a text at several places at once, as one step that can be undone.
 *
 * What a cell's results change (MdCells.h) belongs to the edit that caused them: the step of the text being written is
 * composed with it, so undoing it takes both back.
 *
 * Qt-free.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace xqt::md {

/// text[at, at + removed.size()) was `removed` and becomes `inserted`.
struct Replacement {
    size_t at = 0;
    std::string removed;
    std::string inserted;
    bool operator==(const Replacement&) const = default;
};

/// Replacements that do not overlap, from the front of the text to its end; every place is one of the text before.
using EditSet = std::vector<Replacement>;

/// The text after them. A replacement that does not fit the text (another text) is left out.
std::string applied(const std::string& text, const EditSet& edits);
/// What takes them back.
EditSet inverse(const EditSet& edits);
/// `first`, and then `second` on the text after it, as one.
EditSet composed(const EditSet& first, const EditSet& second);
/// Where a place of the text before is after them. What is inserted right at it comes behind it.
size_t movedBy(const EditSet& edits, size_t place);

}  // namespace xqt::md
