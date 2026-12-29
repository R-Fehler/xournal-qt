#include "TypstHighlighter.h"

#include <QTextDocument>
#include <algorithm>

namespace xqt::typst {

TypstHighlighter::TypstHighlighter(QTextDocument* document): SourceHighlighter(document) { colourWhole(); }

std::vector<source::Span> TypstHighlighter::spansOf(const QString& text) const {
    std::vector<source::Span> spans;
    for (const source::CodeBlock& b: source::codeBlocks(text, true)) {
        source::addColours(spans, text.mid(b.start, b.end - b.start), b.language, b.start);
    }
    return spans;
}

QTextCharFormat TypstHighlighter::formatOf(TokenKind kind) {
    // (each at least 4.5:1 on the editor's white)
    QTextCharFormat f;
    const auto color = [&](QRgb rgb) { f.setForeground(QColor(rgb)); };
    switch (kind) {
        case TokenKind::Heading:
            color(0x1d4ed8);
            f.setFontWeight(QFont::Bold);
            break;
        case TokenKind::Strong:
            f.setFontWeight(QFont::Bold);
            break;
        case TokenKind::Emphasis:
            f.setFontItalic(true);
            break;
        case TokenKind::ListMark:
        case TokenKind::Escape:
            color(0xb45309);
            break;
        case TokenKind::Raw:
            color(0x4d5a66);
            break;
        case TokenKind::Label:
            color(0x0f766e);
            break;
        case TokenKind::Link:
            color(0x1d4ed8);
            f.setFontUnderline(true);
            break;
        case TokenKind::Formula:
            color(0x7c3a10);
            break;
        case TokenKind::Keyword:
            color(0xb4235f);
            break;
        case TokenKind::Function:
            color(0x6d28d9);
            break;
        case TokenKind::String:
            color(0x15703a);
            break;
        case TokenKind::Number:
            color(0xa03c00);
            break;
        case TokenKind::Comment:
            color(0x667079);
            f.setFontItalic(true);
            break;
        case TokenKind::Mark:
            color(0x5f6368);
            break;
    }
    return f;
}

int TypstHighlighter::stateOf(const OpenModes& open) {
    if (open.isEmpty()) {
        return 0;
    }
    const auto known = stateNumbers.constFind(open);
    if (known != stateNumbers.constEnd()) {
        return *known;
    }
    states.push_back(open);
    const int number = static_cast<int>(states.size());
    stateNumbers.insert(open, number);
    return number;
}

void TypstHighlighter::colour(const QString& text) {
    const int before = previousBlockState();
    OpenModes open = before > 0 && before <= static_cast<int>(states.size()) ? states[static_cast<size_t>(before - 1)] :
                                                                               OpenModes();
    for (const Token& token: tokenize(text, open)) {
        if (token.kind == TokenKind::Heading || token.kind == TokenKind::Strong || token.kind == TokenKind::Emphasis) {
            // (what lies in it keeps what it says about the letters: *_both_*)
            for (qsizetype i = token.start; i < token.start + token.length; ++i) {
                QTextCharFormat f = format(static_cast<int>(i));
                f.merge(formatOf(token.kind));
                setFormat(static_cast<int>(i), 1, f);
            }
        } else {
            QTextCharFormat f = format(static_cast<int>(token.start));
            f.merge(formatOf(token.kind));
            setFormat(static_cast<int>(token.start), static_cast<int>(token.length), f);
        }
    }
    setCurrentBlockState(stateOf(open));
}

std::vector<SourceMark> TypstHighlighter::marksOf(const std::vector<Diagnostic>& diagnostics) {
    std::vector<SourceMark> marks;
    for (size_t i = 0; i < diagnostics.size(); ++i) {
        const Diagnostic& d = diagnostics[i];
        if (d.start >= 0 && d.file.isEmpty()) {
            marks.push_back({static_cast<int>(d.start), static_cast<int>(d.end), d.error, static_cast<int>(i)});
        }
    }
    return marks;
}

void TypstHighlighter::setDiagnostics(const std::vector<Diagnostic>& diagnostics) { setMarks(marksOf(diagnostics)); }

}  // namespace xqt::typst
