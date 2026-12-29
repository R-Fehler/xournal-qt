#include "SourceEdit.h"

#include <QRegularExpression>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <algorithm>
#include <vector>

namespace xqt::source {

namespace {
/// The lines the selection touches (not one that it only ends at the beginning of).
std::vector<QTextBlock> linesOf(const QTextDocument& document, const Selection& s) {
    const int from = std::min(s.anchor, s.caret), to = std::max(s.anchor, s.caret);
    std::vector<QTextBlock> lines;
    for (QTextBlock b = document.findBlock(from); b.isValid() && (lines.empty() || b.position() < to); b = b.next()) {
        lines.push_back(b);
    }
    return lines;
}

/// The selection, as cursors that move with the changes.
struct Kept {
    Kept(QTextDocument& document, const Selection& s): anchor(&document), caret(&document) {
        anchor.setPosition(s.anchor);
        caret.setPosition(s.caret);
    }
    Selection now() const { return {anchor.position(), caret.position()}; }
    QTextCursor anchor, caret;
};

int spacesAt(const QString& line) {
    int n = 0;
    while (n < line.size() && line[n] == u' ') {
        ++n;
    }
    return n;
}
}  // namespace

QString textOf(const QTextDocument& document) {
    QString text = document.toRawText();
    text.replace(QChar::ParagraphSeparator, u'\n');
    return text;
}

QString stepOf(int step) { return step == TAB ? QStringLiteral("\t") : QString(step, u' '); }

std::optional<int> indentIn(const QString& text) {
    // The smallest one of the lines (a single space is of a comment's * or an alignment)
    int least = 0, looked = 0;
    for (qsizetype at = 0; at < text.size() && looked < 2000; ++looked) {
        if (text[at] == u'\t') {
            return TAB;
        }
        qsizetype end = at;
        while (end < text.size() && text[end] == u' ') {
            ++end;
        }
        if (const int n = static_cast<int>(end - at); n > 1 && end < text.size() && text[end] != u'\n') {
            least = least == 0 ? n : std::min(least, n);
        }
        const qsizetype next = text.indexOf(u'\n', end);
        at = next < 0 ? text.size() : next + 1;
    }
    return least > 0 ? std::optional<int>(std::min(least, 8)) : std::nullopt;
}

Selection indent(QTextDocument& document, Selection s, int step) {
    const std::vector<QTextBlock> lines = linesOf(document, s);
    QTextCursor c(&document);
    if (lines.size() < 2) {
        c.setPosition(s.anchor);
        c.setPosition(s.caret, QTextCursor::KeepAnchor);
        const int column = c.selectionStart() - document.findBlock(c.selectionStart()).position();
        c.insertText(step == TAB ? stepOf(step) : QString(step - column % step, u' '));
        return {c.position(), c.position()};
    }
    Kept kept(document, s);
    c.beginEditBlock();
    for (const QTextBlock& line: lines) {
        if (line.length() > 1) {  // (an empty line stays empty)
            c.setPosition(line.position());
            c.insertText(stepOf(step));
        }
    }
    c.endEditBlock();
    return kept.now();
}

Selection unindent(QTextDocument& document, Selection s, int step) {
    Kept kept(document, s);
    QTextCursor c(&document);
    c.beginEditBlock();
    for (const QTextBlock& line: linesOf(document, s)) {
        const QString text = line.text();
        const int n = text.startsWith(u'\t') ? 1 : std::min(step, spacesAt(text));
        c.setPosition(line.position());
        c.setPosition(line.position() + n, QTextCursor::KeepAnchor);
        c.removeSelectedText();
    }
    c.endEditBlock();
    return kept.now();
}

Selection surround(QTextDocument& document, Selection s, const QString& sign) {
    const int from = std::min(s.anchor, s.caret), to = std::max(s.anchor, s.caret);
    const int n = static_cast<int>(sign.size());
    QTextCursor c(&document);
    const auto at = [&](int position) {
        if (position < 0 || position + n > document.characterCount() - 1) {
            return false;
        }
        c.setPosition(position);
        c.setPosition(position + n, QTextCursor::KeepAnchor);
        return c.selectedText() == sign;
    };
    c.beginEditBlock();
    Selection now;
    if (at(from - n) && at(to)) {
        c.setPosition(to);
        c.setPosition(to + n, QTextCursor::KeepAnchor);
        c.removeSelectedText();
        c.setPosition(from - n);
        c.setPosition(from, QTextCursor::KeepAnchor);
        c.removeSelectedText();
        now = {from - n, to - n};
    } else {
        c.setPosition(to);
        c.insertText(sign);
        c.setPosition(from);
        c.insertText(sign);
        now = {from + n, to + n};
    }
    c.endEditBlock();
    return now;
}

namespace {
/// Comments with an end: each line in one of its own
Selection toggleClosedComment(QTextDocument& document, Selection s, const QString& sign, const QString& end) {
    const std::vector<QTextBlock> lines = linesOf(document, s);
    const QRegularExpression mark(QStringLiteral("^(\\s*)%1 ?(.*?) ?%2\\s*$")
                                          .arg(QRegularExpression::escape(sign), QRegularExpression::escape(end)));
    const bool all = std::all_of(lines.begin(), lines.end(), [&](const QTextBlock& b) {
        return b.text().trimmed().isEmpty() || mark.match(b.text()).hasMatch();
    });
    Kept kept(document, s);
    QTextCursor c(&document);
    c.beginEditBlock();
    for (const QTextBlock& b: lines) {
        if (b.text().trimmed().isEmpty() && lines.size() > 1) {
            continue;
        }
        const int at = b.position();
        if (const QRegularExpressionMatch m = mark.match(b.text()); all && m.hasMatch()) {
            const int from = at + static_cast<int>(m.capturedStart(2)), to = at + static_cast<int>(m.capturedEnd(2));
            c.setPosition(to);
            c.setPosition(at + static_cast<int>(b.text().size()), QTextCursor::KeepAnchor);
            c.removeSelectedText();
            c.setPosition(at + static_cast<int>(m.capturedLength(1)));
            c.setPosition(from, QTextCursor::KeepAnchor);
            c.removeSelectedText();
        } else {
            // (the cursor at the end of the line stays before the end of the comment)
            kept.anchor.setKeepPositionOnInsert(true);
            kept.caret.setKeepPositionOnInsert(true);
            c.setPosition(at + static_cast<int>(b.text().size()));
            c.insertText(u' ' + end);
            kept.anchor.setKeepPositionOnInsert(false);
            kept.caret.setKeepPositionOnInsert(false);
            c.setPosition(at + spacesAt(b.text()));
            c.insertText(sign + u' ');
        }
    }
    c.endEditBlock();
    return kept.now();
}
}  // namespace

Selection toggleComment(QTextDocument& document, Selection s, const QString& sign, const QString& end) {
    if (!end.isEmpty()) {
        return toggleClosedComment(document, s, sign, end);
    }
    const std::vector<QTextBlock> lines = linesOf(document, s);
    const QRegularExpression mark(QStringLiteral("^(\\s*)%1 ?").arg(QRegularExpression::escape(sign)));
    const bool all =
            std::all_of(lines.begin(), lines.end(),
                        [&](const QTextBlock& b) {
                            return b.text().trimmed().isEmpty() || mark.match(b.text()).hasMatch();
                        }) &&
            std::any_of(lines.begin(), lines.end(), [](const QTextBlock& b) { return !b.text().trimmed().isEmpty(); });
    int column = 1000;  // (all of them at the same place, as far in as the outermost line)
    for (const QTextBlock& b: lines) {
        if (!b.text().trimmed().isEmpty()) {
            column = std::min(column, spacesAt(b.text()));
        }
    }
    Kept kept(document, s);
    QTextCursor c(&document);
    c.beginEditBlock();
    for (const QTextBlock& b: lines) {
        if (all) {
            const QRegularExpressionMatch m = mark.match(b.text());
            if (m.hasMatch()) {
                c.setPosition(b.position() + static_cast<int>(m.capturedLength(1)));
                c.setPosition(b.position() + static_cast<int>(m.capturedLength(0)), QTextCursor::KeepAnchor);
                c.removeSelectedText();
            }
        } else if (!b.text().trimmed().isEmpty() || lines.size() == 1) {
            c.setPosition(b.position() + std::min(column, static_cast<int>(b.text().size())));
            c.insertText(sign + u' ');
        }
    }
    c.endEditBlock();
    return kept.now();
}

namespace {
/// The level of the first of the lines that is a heading decides for all: the next one is `next` of it
template <class Next>
Selection headings(QTextDocument& document, Selection s, QChar sign, Next nextOf) {
    const std::vector<QTextBlock> lines = linesOf(document, s);
    const QRegularExpression mark(QStringLiteral("^(\\s*)(%1+) ").arg(sign));
    // (the level of the first line decides for all)
    int level = 0;
    for (const QTextBlock& b: lines) {
        if (const QRegularExpressionMatch m = mark.match(b.text()); m.hasMatch()) {
            level = static_cast<int>(m.capturedLength(2));
            break;
        }
    }
    const int next = nextOf(level);
    Kept kept(document, s);
    QTextCursor c(&document);
    c.beginEditBlock();
    for (const QTextBlock& b: lines) {
        if (b.text().trimmed().isEmpty() && lines.size() > 1) {
            continue;
        }
        const QRegularExpressionMatch m = mark.match(b.text());
        const int at = b.position() + spacesAt(b.text());
        c.setPosition(at);
        if (m.hasMatch()) {
            c.setPosition(b.position() + static_cast<int>(m.capturedLength(0)), QTextCursor::KeepAnchor);
        }
        c.insertText(next == 0 ? QString() : QString(next, sign) + u' ');
    }
    c.endEditBlock();
    return kept.now();
}
}  // namespace

Selection heading(QTextDocument& document, Selection s, QChar sign) {
    return headings(document, s, sign, [](int level) { return level >= 3 ? 0 : level + 1; });
}

Selection headingOf(QTextDocument& document, Selection s, QChar sign, int wanted) {
    return headings(document, s, sign, [wanted](int level) { return level == wanted ? 0 : wanted; });
}

Selection toggleList(QTextDocument& document, Selection s, const QString& wanted) {
    const std::vector<QTextBlock> lines = linesOf(document, s);
    static const QRegularExpression mark(QStringLiteral("^(\\s*)([-+]) "));
    const bool all =
            std::all_of(lines.begin(), lines.end(),
                        [&](const QTextBlock& b) {
                            const QRegularExpressionMatch m = mark.match(b.text());
                            return b.text().trimmed().isEmpty() ||
                                   (m.hasMatch() && m.captured(2) + u' ' == wanted);
                        }) &&
            std::any_of(lines.begin(), lines.end(), [](const QTextBlock& b) { return !b.text().trimmed().isEmpty(); });
    Kept kept(document, s);
    QTextCursor c(&document);
    c.beginEditBlock();
    for (const QTextBlock& b: lines) {
        if (b.text().trimmed().isEmpty() && lines.size() > 1) {
            continue;
        }
        const QRegularExpressionMatch m = mark.match(b.text());
        c.setPosition(b.position() + spacesAt(b.text()));
        if (m.hasMatch()) {
            c.setPosition(b.position() + static_cast<int>(m.capturedLength(0)), QTextCursor::KeepAnchor);
        }
        c.insertText(all ? QString() : wanted);
    }
    c.endEditBlock();
    return kept.now();
}

Selection moveLines(QTextDocument& document, Selection s, bool down) {
    const std::vector<QTextBlock> lines = linesOf(document, s);
    const QTextBlock other = down ? lines.back().next() : lines.front().previous();
    if (!other.isValid()) {
        return s;
    }
    const QString passed = other.text();
    const int from = std::min(other.position(), lines.front().position());
    const QTextBlock last = down ? other : lines.back();
    const int to = last.position() + last.length() - 1;
    QStringList moved;
    for (const QTextBlock& b: lines) {
        moved << b.text();
    }
    const QString text = moved.join(u'\n');
    QTextCursor c(&document);
    c.setPosition(from);
    c.setPosition(to, QTextCursor::KeepAnchor);
    c.insertText(down ? passed + u'\n' + text : text + u'\n' + passed);
    const int by = static_cast<int>(passed.size() + 1) * (down ? 1 : -1);
    // (a selection up to the start of the line after them ends at their end where there is none now)
    const int size = document.characterCount() - 1;
    return {std::clamp(s.anchor + by, 0, size), std::clamp(s.caret + by, 0, size)};
}

Selection copyLines(QTextDocument& document, Selection s, bool down) {
    const std::vector<QTextBlock> lines = linesOf(document, s);
    QString text;
    for (const QTextBlock& b: lines) {
        text += u'\n' + b.text();
    }
    QTextCursor c(&document);
    c.setPosition(lines.back().position() + lines.back().length() - 1);
    c.insertText(text);
    const int by = down ? static_cast<int>(text.size()) : 0;
    return {s.anchor + by, s.caret + by};
}

Selection deleteLines(QTextDocument& document, Selection s) {
    const std::vector<QTextBlock> lines = linesOf(document, s);
    const int column = s.caret - document.findBlock(s.caret).position();
    int from = lines.front().position(), to = lines.back().position() + lines.back().length() - 1;
    if (lines.back().next().isValid()) {
        ++to;
    } else if (from > 0) {
        --from;
    }
    QTextCursor c(&document);
    c.setPosition(from);
    c.setPosition(to, QTextCursor::KeepAnchor);
    c.removeSelectedText();
    const QTextBlock now = c.block();
    const int at = now.position() + std::min(column, now.length() - 1);
    return {at, at};
}

Selection wholeLines(const QTextDocument& document, Selection s) {
    const QTextBlock last = document.findBlock(std::max(s.anchor, s.caret));
    return {document.findBlock(std::min(s.anchor, s.caret)).position(),
            last.next().isValid() ? last.next().position() : last.position() + last.length() - 1};
}

Selection openLine(QTextDocument& document, Selection s, bool below) {
    const QTextBlock line = document.findBlock(s.caret);
    const QString lead(spacesAt(line.text()), u' ');
    const int at = below ? line.position() + line.length() - 1 : line.position();
    QTextCursor c(&document);
    c.setPosition(at);
    c.insertText(below ? u'\n' + lead : lead + u'\n');
    const int caret = at + static_cast<int>(lead.size()) + (below ? 1 : 0);
    return {caret, caret};
}

std::optional<std::pair<int, int>> bracketsAt(const QTextDocument& document, int position) {
    static const QString open = QStringLiteral("([{"), close = QStringLiteral(")]}");
    constexpr int FAR = 40000;
    QTextBlock b = document.findBlock(position);
    QString text = b.text();
    const int column = position - b.position();
    for (int i: {column - 1, column}) {
        if (i < 0 || i >= text.size() || (i > 0 && text[i - 1] == u'\\')) {
            continue;
        }
        const qsizetype opens = open.indexOf(text[i]), closes = close.indexOf(text[i]);
        if (opens < 0 && closes < 0) {
            continue;
        }
        const int by = opens >= 0 ? 1 : -1;
        const QChar same = text[i], other = opens >= 0 ? close[opens] : open[closes];
        const int from = b.position() + i;
        int depth = 0;
        for (int n = 0; n < FAR && b.isValid(); ++n) {
            if (i >= 0 && i < text.size()) {
                const bool escaped = i > 0 && text[i - 1] == u'\\';
                depth += escaped ? 0 : text[i] == same ? 1 : text[i] == other ? -1 : 0;
                if (depth == 0) {
                    const int at = b.position() + i;
                    return std::pair{std::min(from, at), std::max(from, at)};
                }
                i += by;
            } else {
                b = by > 0 ? b.next() : b.previous();
                text = b.text();
                i = by > 0 ? 0 : static_cast<int>(text.size()) - 1;
            }
        }
        return std::nullopt;
    }
    return std::nullopt;
}

int homeOf(const QTextDocument& document, int position) {
    const QTextBlock line = document.findBlock(position);
    const QString text = line.text();
    int in = 0;
    while (in < text.size() && text[in].isSpace()) {
        ++in;
    }
    return line.position() + (position - line.position() == in ? 0 : in);
}

Selection insertSnippet(QTextDocument& document, int from, int to, const QString& snippet) {
    const int size = document.characterCount() - 1;
    from = std::clamp(from, 0, size);
    to = std::clamp(to, from, size);
    // The text without the marks, and where the first place to fill in is
    const QString indentation(spacesAt(document.findBlock(from).text()), u' ');
    QString text;
    int first = -1, firstEnd = -1;
    for (qsizetype i = 0; i < snippet.size(); ++i) {
        if (snippet[i] == u'$' && i + 1 < snippet.size() && snippet[i + 1] == u'{') {
            const qsizetype end = snippet.indexOf(u'}', i + 2);
            if (end > 0) {
                const QString name = snippet.mid(i + 2, end - i - 2);
                if (first < 0) {
                    first = static_cast<int>(text.size());
                    firstEnd = first + static_cast<int>(name.size());
                }
                text += name;
                i = end;
                continue;
            }
        }
        text += snippet[i];
        if (snippet[i] == u'\n') {
            text += indentation;
        }
    }
    QTextCursor c(&document);
    c.beginEditBlock();
    c.setPosition(from);
    c.setPosition(to, QTextCursor::KeepAnchor);
    c.insertText(text);
    c.endEditBlock();
    if (first < 0) {
        return {from + static_cast<int>(text.size()), from + static_cast<int>(text.size())};
    }
    return {from + first, from + firstEnd};
}

QString onOwnLine(const QTextDocument& document, int at, const QString& snippet) {
    const QTextBlock b = document.findBlock(at);
    return at > b.position() && !b.text().left(at - b.position()).trimmed().isEmpty() ? u'\n' + snippet : snippet;
}

}  // namespace xqt::source
