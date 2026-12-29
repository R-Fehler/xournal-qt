#include "SourceHighlighter.h"

#include <QTextBlock>
#include <QTextDocument>
#include <algorithm>

namespace xqt {

SourceHighlighter::SourceHighlighter(QTextDocument* document): QSyntaxHighlighter(document) {}

void SourceHighlighter::colour(const QString&) {}

void SourceHighlighter::highlightBlock(const QString& text) {
    colour(text);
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

void SourceHighlighter::setMarks(const std::vector<SourceMark>& now) {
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
    for (const SourceMark& m: now) {
        QTextCursor cursor(document());
        cursor.setPosition(std::clamp(m.start, 0, length));
        cursor.setPosition(std::clamp(m.end, 0, length), QTextCursor::KeepAnchor);
        marks.push_back({cursor, m.error, m.index});
    }
    blocksOf();
    std::sort(lines.begin(), lines.end());
    lines.erase(std::unique(lines.begin(), lines.end()), lines.end());
    for (const int line: lines) {
        rehighlightBlock(document()->findBlockByNumber(line));
    }
}

QHash<int, int> SourceHighlighter::markedLines() const {
    QHash<int, int> lines;
    for (const Mark& mark: marks) {
        int& level = lines[document()->findBlock(mark.cursor.selectionStart()).blockNumber()];
        level = std::max(level, mark.error ? 2 : 1);
    }
    return lines;
}

int SourceHighlighter::positionOf(int index) const {
    for (const Mark& mark: marks) {
        if (mark.index == index) {
            return mark.cursor.selectionStart();
        }
    }
    return -1;
}

}  // namespace xqt
