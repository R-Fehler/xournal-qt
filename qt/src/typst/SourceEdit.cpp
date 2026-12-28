#include "SourceEdit.h"

#include <QRegularExpression>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <algorithm>
#include <vector>

namespace xqt::typst::edit {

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

Selection indent(QTextDocument& document, Selection s) {
    const std::vector<QTextBlock> lines = linesOf(document, s);
    QTextCursor c(&document);
    if (lines.size() < 2) {
        c.setPosition(s.anchor);
        c.setPosition(s.caret, QTextCursor::KeepAnchor);
        const int column = c.selectionStart() - document.findBlock(c.selectionStart()).position();
        c.insertText(QString(INDENT - column % INDENT, u' '));
        return {c.position(), c.position()};
    }
    Kept kept(document, s);
    c.beginEditBlock();
    for (const QTextBlock& line: lines) {
        if (line.length() > 1) {  // (an empty line stays empty)
            c.setPosition(line.position());
            c.insertText(QString(INDENT, u' '));
        }
    }
    c.endEditBlock();
    return kept.now();
}

Selection unindent(QTextDocument& document, Selection s) {
    Kept kept(document, s);
    QTextCursor c(&document);
    c.beginEditBlock();
    for (const QTextBlock& line: linesOf(document, s)) {
        const QString text = line.text();
        const int n = text.startsWith(u'\t') ? 1 : std::min(INDENT, spacesAt(text));
        c.setPosition(line.position());
        c.setPosition(line.position() + n, QTextCursor::KeepAnchor);
        c.removeSelectedText();
    }
    c.endEditBlock();
    return kept.now();
}

Selection newLine(QTextDocument& document, Selection s) {
    QTextCursor c(&document);
    c.beginEditBlock();
    c.setPosition(s.anchor);
    c.setPosition(s.caret, QTextCursor::KeepAnchor);
    c.removeSelectedText();
    const QTextBlock block = c.block();
    const QString before = block.text().left(c.positionInBlock());
    static const QRegularExpression item(QStringLiteral("^(\\s*)([-+]) +"));
    const QRegularExpressionMatch m = item.match(before);
    if (m.hasMatch() && m.capturedLength() == before.size() && c.atBlockEnd()) {
        // An item without text: the list ends
        c.setPosition(block.position(), QTextCursor::KeepAnchor);
        c.removeSelectedText();
        c.endEditBlock();
        return {c.position(), c.position()};
    }
    qsizetype lead = 0;
    while (lead < before.size() && (before[lead] == u' ' || before[lead] == u'\t')) {
        ++lead;
    }
    QString next = u'\n' + before.left(lead);
    const QString trimmed = before.trimmed();
    if (m.hasMatch()) {
        next += m.captured(2) + u' ';
    } else if (trimmed.endsWith(u'(') || trimmed.endsWith(u'[') || trimmed.endsWith(u'{')) {
        next += QString(INDENT, u' ');
        const QChar after = document.characterAt(c.position());
        if (after == u')' || after == u']' || after == u'}') {
            // Between a pair of brackets: the closing one gets a line of its own
            c.insertText(next);
            const int caret = c.position();
            c.insertText(u'\n' + before.left(lead));
            c.endEditBlock();
            return {caret, caret};
        }
    }
    c.insertText(next);
    c.endEditBlock();
    return {c.position(), c.position()};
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

Selection toggleComment(QTextDocument& document, Selection s) {
    const std::vector<QTextBlock> lines = linesOf(document, s);
    static const QRegularExpression mark(QStringLiteral("^(\\s*)// ?"));
    const bool all =
            std::all_of(lines.begin(), lines.end(),
                        [](const QTextBlock& b) {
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
            c.insertText(QStringLiteral("// "));
        }
    }
    c.endEditBlock();
    return kept.now();
}

}  // namespace xqt::typst::edit
