/*
 * xournal-qt: changes of a source text beyond typing (SourceTyping.h): indenting, signs around the selection,
 * comments, whole lines. Each is one undo step of the document. What a language calls them with is in its SourceLanguage.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QString>
#include <optional>
#include <utility>

class QTextDocument;

namespace xqt::source {

constexpr int INDENT = 2;  ///< spaces of a step, if nothing else is said
constexpr int TAB = 0;     ///< in place of a number of spaces: a tab
/// A place in a text to go to by its name: a heading (level from 1), or a label (level 0)
struct Landmark {
    QString title;
    int level = 1;
    int position = 0;  ///< where its line begins (a label: where it is)
    bool operator==(const Landmark&) const = default;
};
/// A step as text
QString stepOf(int step);
/// The steps a text has: how many spaces, or TAB. Nothing: no line of it is indented
std::optional<int> indentIn(const QString& text);

/// The selection after a change (anchor == caret: none).
struct Selection {
    int anchor = 0;
    int caret = 0;
    bool operator==(const Selection&) const = default;
};

/// The document's text as it is (QTextDocument::toPlainText turns no-break spaces into spaces).
QString textOf(const QTextDocument& document);

/// Tab: spaces up to the next stop, or with several lines selected these lines moved in.
Selection indent(QTextDocument& document, Selection selection, int step = INDENT);
/// Shift+Tab: the lines moved out.
Selection unindent(QTextDocument& document, Selection selection, int step = INDENT);
/// The selection between `sign`s ("*", "_", "`", "$"), or without them if it is; no selection: the caret between two.
Selection surround(QTextDocument& document, Selection selection, const QString& sign);
/// The lines as comments (`mark` and a space before them), or no comments any more if all of them are.
/// `end`: what a comment ends with, for languages without comments up to the end of a line.
Selection toggleComment(QTextDocument& document, Selection selection, const QString& mark, const QString& end = {});
/// The lines as headings of `sign`s, one level deeper each time ("= " to "=== "), then plain again.
Selection heading(QTextDocument& document, Selection selection, QChar sign);
/// The lines as headings of this level (0: plain text), or plain if they are just that.
Selection headingOf(QTextDocument& document, Selection selection, QChar sign, int level);
/// The lines as items of a list with `mark` ("- " or "+ "), or plain again if all of them are.
Selection toggleList(QTextDocument& document, Selection selection, const QString& mark);
/// The lines the selection touches: one place up or down, a copy of them there (the selection goes along), or gone.
Selection moveLines(QTextDocument& document, Selection selection, bool down);
Selection copyLines(QTextDocument& document, Selection selection, bool down);
Selection deleteLines(QTextDocument& document, Selection selection);
/// These lines selected with their ends; again: the next one, too. (Changes nothing.)
Selection wholeLines(const QTextDocument& document, Selection selection);
/// An empty line, as far in as this one, below or above it: the cursor goes there.
Selection openLine(QTextDocument& document, Selection selection, bool below);
/// The bracket before or after `position` and its other half, as they are in the text; nothing: none, or too far away
std::optional<std::pair<int, int>> bracketsAt(const QTextDocument& document, int position);
/// Where the text of the line with `position` begins after its spaces, or the line, if it is there already
int homeOf(const QTextDocument& document, int position);
/// `snippet` in place of the text from `from` to `to`: `${name}` in it marks a place to fill in, written as `name`. The
/// first such place is selected after it (or the cursor is there if it has no name); without one the cursor is at the
/// end. Its lines after the first are as far in as the line it goes into.
Selection insertSnippet(QTextDocument& document, int from, int to, const QString& snippet);
/// `snippet` as a block of its own at `at`: on a new line if there is text before it on its line.
QString onOwnLine(const QTextDocument& document, int at, const QString& snippet);

}  // namespace xqt::source
