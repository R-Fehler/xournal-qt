/*
 * xournal-qt: Typst text in colours in the editor (TypstTokens.h), and what the compiler said of it as marks
 * (SourceHighlighter.h).
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QHash>
#include <vector>

#include "editor/SourceHighlighter.h"

#include "Typesetter.h"
#include "TypstTokens.h"

namespace xqt::typst {

class TypstHighlighter final: public SourceHighlighter {
    Q_OBJECT
public:
    explicit TypstHighlighter(QTextDocument* document);

    /// What the compiler said about this text: marked where it has a place in the document itself.
    void setDiagnostics(const std::vector<Diagnostic>& diagnostics);
    /// They as marks: those that have a place in this text, by their index.
    static std::vector<SourceMark> marksOf(const std::vector<Diagnostic>& diagnostics);

    static QTextCharFormat formatOf(TokenKind kind);

protected:
    void colour(const QString& line) override;
    std::vector<source::Span> spansOf(const QString& text) const override;  ///< (the code in ``` blocks)

private:
    /// Open modes ↔ block states (QTextBlock keeps one number a line; a changed one highlights the next line too)
    int stateOf(const OpenModes& open);
    std::vector<OpenModes> states;
    QHash<OpenModes, int> stateNumbers;
};

}  // namespace xqt::typst
