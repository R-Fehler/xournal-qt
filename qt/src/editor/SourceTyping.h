/*
 * xournal-qt: what typing in a source does beyond putting in the letter: lists that go on, are numbered and nested;
 * brackets and quotes in pairs, or around the selection; an address pasted on a selection. What the marks of a list and
 * the pairs are is the language's (SourceLanguage). Each change is one undo step.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QRegularExpression>
#include <QString>
#include <optional>

#include "SourceEdit.h"

namespace xqt::source {

/// The items of plain text: "- ", "* ", "+ ", "1. ", "1) ". A pattern of items has the space before the mark as its
/// first part and the mark as its second, and takes the spaces after it, too.
const QRegularExpression& plainItems();

/// Enter: the next line as far in as this one, one step more after one of `deeperAfter`, and with the mark of a list item
/// (the next number, those after it follow; an empty check box). On an item without text the list ends, or goes on one
/// level further out.
Selection newLine(QTextDocument& document, Selection selection, int step = INDENT,
                  const QRegularExpression& items = plainItems(), const QString& deeperAfter = QStringLiteral("([{"));
/// Tab and Shift+Tab for items: with the cursor before an item's text, or lines selected that begin with one, they
/// become items of the one above, or of the next list further out. Nothing: no items there.
std::optional<Selection> nestItems(QTextDocument& document, Selection selection, bool deeper, int step,
                                   const QRegularExpression& items);
/// The numbers from the item in this line on, counted from the item before it; `first`: its number if there is none.
void renumber(QTextDocument& document, int line, const QRegularExpression& items, qint64 first = -1);
/// The number of the item in this line; -1: it has none
qint64 numberIn(const QTextDocument& document, int line, const QRegularExpression& items);
/// The lines moved (moveLines) or deleted (deleteLines), and a numbered list they are in counted again. (Not one where
/// all have the same number.)
Selection moveItems(QTextDocument& document, Selection selection, bool down, const QRegularExpression& items);
Selection deleteItems(QTextDocument& document, Selection selection, const QRegularExpression& items);

/// What is written in pairs.
struct Pairs {
    QString open, close;  ///< the brackets, each with its other half at the same place
    QString quotes;       ///< signs that end what they begin
    QString around;       ///< signs that only go around a selection
};
/// `sign` was typed: both halves of a pair, both around the selection, or over the half that is there. Nothing: it is
/// typed as any letter.
std::optional<Selection> typePaired(QTextDocument& document, Selection selection, QChar sign, const Pairs& pairs);
/// Backspace between the two halves of an empty pair: both go. Nothing: not there.
std::optional<Selection> erasePair(QTextDocument& document, Selection selection, const Pairs& pairs);

/// One address of the web or of a mail and nothing else (as it is pasted)
bool isAddress(const QString& text);

struct Counts {
    int words = 0, characters = 0;  ///< (without the line breaks)
};
Counts count(const QString& text);

}  // namespace xqt::source
