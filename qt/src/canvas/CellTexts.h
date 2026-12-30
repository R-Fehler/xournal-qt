/*
 * xournal-qt: the Markdown texts of a document of pages that have calculating cells, in the order they are read (qt/docs/features/calc-cells.md,
 * "A document has values of its own"): their cells go on from one to the next. A `.md` file is one text and has no others.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <string>
#include <vector>

#include "FindReplace.h"
#include "MdCells.h"

namespace xqt {

class DocumentSession;
class MarkdownSession;

struct CellText {
    replace::Target target;
    std::string text;
    std::vector<md::cells::Cell> cells;
    bool written = false;  ///< the one being written (its text and cells are not read here: the editor has them)
};

/// The texts with cells, in reading order, and the one of `written` in its place among them (null: none is written). A page's text
/// is one text, at the first page it flows over. Those on hidden layers are left out. Takes the document's lock (shared).
std::vector<CellText> cellTexts(DocumentSession& session, const MarkdownSession* written);

}  // namespace xqt
