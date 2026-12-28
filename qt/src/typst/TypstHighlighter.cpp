#include "TypstHighlighter.h"

#include <QTextBlock>
#include <QTextDocument>
#include <algorithm>

namespace xqt::typst {

TypstHighlighter::TypstHighlighter(QTextDocument* document): QSyntaxHighlighter(document) {}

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

void TypstHighlighter::highlightBlock(const QString& text) {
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
    const int start = currentBlock().position();
    for (const Mark& mark: marks) {
        // (an empty place, "expected …": the letter before it)
        int from = mark.cursor.selectionStart() - start, to = mark.cursor.selectionEnd() - start;
        if (from == to) {
            --from;
        }
        from = std::max(from, 0);
        to = std::min(to, static_cast<int>(text.size()));
        for (int i = from; i < to; ++i) {
            QTextCharFormat f = format(i);
            f.setBackground(QColor(mark.error ? 0xffd9d6 : 0xffecc2));
            setFormat(i, 1, f);
        }
    }
}

void TypstHighlighter::setDiagnostics(const std::vector<Diagnostic>& diagnostics) {
    std::vector<int> lines;
    const auto blocksOf = [&] {
        for (const Mark& mark: marks) {
            const QTextBlock last = document()->findBlock(mark.cursor.selectionEnd());
            for (QTextBlock b = document()->findBlock(mark.cursor.selectionStart()); b.isValid(); b = b.next()) {
                lines.push_back(b.blockNumber());
                if (b == last) {
                    break;
                }
            }
        }
    };
    blocksOf();
    marks.clear();
    const int length = document()->characterCount() - 1;
    for (size_t i = 0; i < diagnostics.size(); ++i) {
        const Diagnostic& d = diagnostics[i];
        if (d.start < 0 || !d.file.isEmpty()) {
            continue;
        }
        QTextCursor cursor(document());
        cursor.setPosition(std::min(static_cast<int>(d.start), length));
        cursor.setPosition(std::min(static_cast<int>(d.end), length), QTextCursor::KeepAnchor);
        marks.push_back({cursor, d.error, static_cast<int>(i)});
    }
    blocksOf();
    std::sort(lines.begin(), lines.end());
    lines.erase(std::unique(lines.begin(), lines.end()), lines.end());
    for (const int line: lines) {
        rehighlightBlock(document()->findBlockByNumber(line));
    }
}

QHash<int, int> TypstHighlighter::markedLines() const {
    QHash<int, int> lines;
    for (const Mark& mark: marks) {
        int& level = lines[document()->findBlock(mark.cursor.selectionStart()).blockNumber()];
        level = std::max(level, mark.error ? 2 : 1);
    }
    return lines;
}

int TypstHighlighter::positionOf(int index) const {
    for (const Mark& mark: marks) {
        if (mark.index == index) {
            return mark.cursor.selectionStart();
        }
    }
    return -1;
}

}  // namespace xqt::typst
