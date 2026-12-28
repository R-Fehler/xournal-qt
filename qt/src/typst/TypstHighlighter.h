/*
 * xournal-qt: Typst text in colours in the editor (TypstTokens.h), and the text that errors and warnings are about on a
 * tinted ground. The marks are tied to the text: they move with what is typed before them, until the next result.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QHash>
#include <QSyntaxHighlighter>
#include <QTextCursor>
#include <vector>

#include "Typesetter.h"
#include "TypstTokens.h"

namespace xqt::typst {

class TypstHighlighter final: public QSyntaxHighlighter {
    Q_OBJECT
public:
    explicit TypstHighlighter(QTextDocument* document);

    /// What the compiler said about this text: marked where it has a place in the document itself.
    void setDiagnostics(const std::vector<Diagnostic>& diagnostics);
    /// The lines (from 0) that have a mark now: 2 an error, 1 a warning.
    QHash<int, int> markedLines() const;
    /// Where diagnostic `index` of the last setDiagnostics is now; -1: nowhere in this document
    int positionOf(int index) const;

    static QTextCharFormat formatOf(TokenKind kind);

protected:
    void highlightBlock(const QString& text) override;

private:
    struct Mark {
        QTextCursor cursor;  ///< selects the text it is about
        bool error = true;
        int index = 0;
    };
    std::vector<Mark> marks;
    /// Open modes ↔ block states (QTextBlock keeps one number a line; a changed one highlights the next line too)
    int stateOf(const OpenModes& open);
    std::vector<OpenModes> states;
    QHash<OpenModes, int> stateNumbers;
};

}  // namespace xqt::typst
