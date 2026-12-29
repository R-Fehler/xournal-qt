/*
 * xournal-qt: code in a source: the blocks of it in a text with markup, their colours (MdHighlight.h), and what the
 * keys do in them. A whole file of code is the same language.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QTextCharFormat>
#include <functional>
#include <vector>

#include "SourceLanguage.h"

namespace xqt {

namespace md {
struct CodeSpan;
}

/// Code of one language ("python", "cpp", "js", …; unknown ones: only what is the same in most).
class CodeLanguage final: public SourceLanguage {
public:
    /// `whole`: a file of it, which has its colours; else a block in a text, which colours it itself.
    explicit CodeLanguage(QString language, bool whole = false);
    QString name() const override { return QStringLiteral("code"); }
    const QString& codeName() const { return language; }
    QString commentMark() const override;
    QString commentEnd() const override;
    QString deeperAfter() const override;
    const QRegularExpression& items() const override;
    source::Pairs pairs() const override;
    SourceHighlighter* highlight(QTextDocument* document) const override;

private:
    QString language;
    bool whole;
};

namespace source {

/// The code between two lines of ``` (their lines not in it).
struct CodeBlock {
    QString language;
    int start = 0, end = 0;  ///< in the text; the end is after the last line's text
};
/// The blocks in a text. `inLine`: they may begin after other text on their line (Typst); else only on lines of their
/// own, and with ~~~, too (Markdown). One that is not closed goes to the end.
std::vector<CodeBlock> codeBlocks(const QString& text, bool inLine);

/// The lines of a text that are not in one of `blocks`: `line` gets each with its place
void eachLineOutside(const QString& text, const std::vector<CodeBlock>& blocks,
                     const std::function<void(const QString& line, int position)>& line);

/// A part of a text with its look
struct Span {
    int start = 0, length = 0;
    QTextCharFormat format;
    bool operator==(const Span&) const = default;
};
/// Colours in bytes of UTF-8 (`text`, which begins at byte `begin` of what they count) as spans of the text; `at` is
/// added to the places
void addSpans(std::vector<Span>& spans, const std::vector<md::CodeSpan>& colours, size_t begin, const QString& text,
              int at = 0);
/// Built with KSyntaxHighlighting
bool coloursAvailable();
/// The colours of code (none: an unknown language, or built without KSyntaxHighlighting); `at` is added to the places
void addColours(std::vector<Span>& spans, const QString& code, const QString& language, int at);

}  // namespace source

}  // namespace xqt
