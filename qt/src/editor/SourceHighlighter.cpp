#include "SourceHighlighter.h"

#include <QTextBlock>
#include <QTextDocument>
#include <algorithm>

namespace xqt {

SourceHighlighter::SourceHighlighter(QTextDocument* document): QSyntaxHighlighter(document) {}

void SourceHighlighter::colour(const QString&) {}

std::vector<source::Span> SourceHighlighter::spansOf(const QString&) const { return {}; }

namespace {
constexpr int LONG = 100'000, VERY_LONG = 1'000'000;  ///< letters
/// The spans of a line, kept with it: they move along when lines come or go before it.
struct LineSpans final: QTextBlockUserData {
    std::vector<source::Span> spans;
};
}  // namespace

void SourceHighlighter::colourWhole() {
    later.setSingleShot(true);
    connect(&later, &QTimer::timeout, this, &SourceHighlighter::updateSpans);
    // (as long as the timer is there: ~QSyntaxHighlighter changes the document once more, after it has gone)
    connect(document(), &QTextDocument::contentsChanged, &later, [this] {
        later.start(document()->characterCount() > LONG ? 250 : 0);
    });
    later.start(0);
}

void SourceHighlighter::updateSpans() {
    QString text = document()->toRawText();
    text.replace(QChar::ParagraphSeparator, u'\n');
    if (text == coloured) {
        return;  // (only the look changed)
    }
    coloured = text;
    const std::vector<source::Span> spans =
            text.size() > VERY_LONG ? std::vector<source::Span>() : spansOf(text);
    // Each line has its own part of them; those that look different now are drawn again
    auto span = spans.begin();
    std::vector<QTextBlock> different;
    for (QTextBlock b = document()->begin(); b.isValid(); b = b.next()) {
        const int start = b.position(), end = start + b.length() - 1;
        std::vector<source::Span> own;
        while (span != spans.end() && span->start + span->length <= start) {
            ++span;
        }
        for (auto s = span; s != spans.end() && s->start < end; ++s) {
            const int from = std::max(s->start, start), to = std::min(s->start + s->length, end);
            if (from < to) {
                own.push_back({from - start, to - from, s->format});
            }
        }
        auto* data = static_cast<LineSpans*>(b.userData());
        if (data ? data->spans != own : !own.empty()) {
            if (!data) {
                data = new LineSpans;
                b.setUserData(data);
            }
            data->spans = std::move(own);
            different.push_back(b);
        }
    }
    for (const QTextBlock& b: different) {
        rehighlightBlock(b);
    }
}

void SourceHighlighter::highlightBlock(const QString& text) {
    colour(text);
    if (const auto* own = static_cast<const LineSpans*>(currentBlockUserData())) {
        for (const source::Span& s: own->spans) {
            for (int i = s.start; i < std::min(s.start + s.length, static_cast<int>(text.size())); ++i) {
                QTextCharFormat f = format(i);
                f.merge(s.format);
                setFormat(i, 1, f);
            }
        }
    }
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
