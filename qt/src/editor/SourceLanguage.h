/*
 * xournal-qt: what a source editor has to know of the language it is written in: what a command does to the text, and
 * its colours. A command has a name ("indent", "strong"); keys, buttons and menus call it by that name.
 *
 * This class is plain text: the commands that are the same everywhere, no colours.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QString>
#include <memory>
#include <optional>

#include "SourceEdit.h"
#include "SourceTyping.h"

class QTextDocument;

namespace xqt {

class SourceHighlighter;

class SourceLanguage {
public:
    virtual ~SourceLanguage() = default;

    /// "typst", "markdown", … ("plain")
    virtual QString name() const;
    /// What begins a comment up to the end of the line ("": the language has none).
    virtual QString commentMark() const;

    /// The items of its lists (source::plainItems says what a pattern has to have; an empty one: no lists)
    virtual const QRegularExpression& items() const;
    /// What is written in pairs
    virtual source::Pairs pairs() const;
    /// `text` as a link to `address` ("": the language has none)
    virtual QString link(const QString& address, const QString& text) const;

    /// Spaces of a step of indentation (the user's setting)
    void setIndent(int spaces) { step = spaces; }
    int indent() const { return step; }

    /// Do a command: one undo step, and the selection after it. Nothing: this language does not have it (the text is as
    /// it was). Here: "indent", "unindent", "newLine", "comment", and those of
    /// lines ("moveLineUp", "copyLineDown", "deleteLine", "selectLine", "lineBelow", …).
    virtual std::optional<source::Selection> run(const QString& command, QTextDocument& document,
                                                 source::Selection selection) const;
    /// A sign was typed, or Backspace (`sign` is \b): the pair of it. Nothing: it is typed as it is.
    std::optional<source::Selection> typed(QChar sign, QTextDocument& document, source::Selection selection) const;

    /// The colours for a text; the document owns them.
    virtual SourceHighlighter* highlight(QTextDocument* document) const;

private:
    int step = source::INDENT;
};

}  // namespace xqt
