/*
 * xournal-qt: what the keys of a source editor do beyond typing (qt/docs/features/typst.md, "Writing"): indenting, the
 * next line of a list, signs around the selection, comments. Each change is one undo step of the document.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QString>

class QTextDocument;

namespace xqt::typst::edit {

constexpr int INDENT = 2;  ///< spaces

/// The selection after a change (anchor == caret: none).
struct Selection {
    int anchor = 0;
    int caret = 0;
    bool operator==(const Selection&) const = default;
};

/// The document's text as it is (QTextDocument::toPlainText turns no-break spaces into spaces).
QString textOf(const QTextDocument& document);

/// Tab: spaces up to the next stop, or with several lines selected these lines moved in.
Selection indent(QTextDocument& document, Selection selection);
/// Shift+Tab: the lines moved out.
Selection unindent(QTextDocument& document, Selection selection);
/// Enter: the next line as far in as this one, one step more after an open bracket, and with the mark of a list item
/// ("- ", "+ "); on an item without text the list ends.
Selection newLine(QTextDocument& document, Selection selection);
/// The selection between `sign`s ("*", "_", "`", "$"), or without them if it is; no selection: the caret between two.
Selection surround(QTextDocument& document, Selection selection, const QString& sign);
/// The lines as comments ("// "), or no comments any more if all of them are.
Selection toggleComment(QTextDocument& document, Selection selection);
/// The lines as headings, one level deeper each time ("= " to "=== "), then plain again.
Selection heading(QTextDocument& document, Selection selection);
/// The lines as items of a list with `mark` ("- " or "+ "), or plain again if all of them are.
Selection toggleList(QTextDocument& document, Selection selection, const QString& mark);
/// `snippet` in place of the text from `from` to `to`: `${name}` in it marks a place to fill in, written as `name`. The
/// first such place is selected after it (or the cursor is there if it has no name); without one the cursor is at the
/// end. Its lines after the first are as far in as the line it goes into.
Selection insertSnippet(QTextDocument& document, int from, int to, const QString& snippet);

}  // namespace xqt::typst::edit
