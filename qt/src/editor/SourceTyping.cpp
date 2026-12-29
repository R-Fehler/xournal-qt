#include "SourceTyping.h"

#include <QTextBlock>
#include <QTextBoundaryFinder>
#include <QTextCursor>
#include <QTextDocument>
#include <algorithm>
#include <map>

namespace xqt::source {

namespace {
constexpr int FAR = 2000;  ///< lines looked at for the rest of a list

struct Item {
    int lead = 0;         ///< how far in it is
    int length = 0;       ///< up to its text
    QString mark;
    qint64 number = -1;   ///< "3." → 3
    int digits = 0;
};

int leadOf(const QString& line) {
    int n = 0;
    while (n < line.size() && (line[n] == u' ' || line[n] == u'\t')) {
        ++n;
    }
    return n;
}

std::optional<Item> itemOf(const QString& line, const QRegularExpression& items) {
    if (items.pattern().isEmpty()) {
        return std::nullopt;
    }
    const QRegularExpressionMatch m = items.match(line);
    if (!m.hasMatch()) {
        return std::nullopt;
    }
    Item item;
    item.lead = static_cast<int>(m.capturedLength(1));
    item.length = static_cast<int>(m.capturedLength(0));
    item.mark = m.captured(2);
    while (item.digits < item.mark.size() && item.mark[item.digits].isDigit()) {
        ++item.digits;
    }
    if (item.digits > 0) {
        item.number = item.mark.left(item.digits).toLongLong();
    }
    return item;
}

/// The item before this one in the same list
std::optional<Item> before(QTextBlock block, int lead, const QRegularExpression& items) {
    int empty = 0;
    for (int n = 0; n < FAR && block.previous().isValid(); ++n) {
        block = block.previous();
        const QString line = block.text();
        if (line.trimmed().isEmpty()) {
            if (++empty > 1) {
                break;
            }
            continue;
        }
        empty = 0;
        const int in = leadOf(line);
        if (in < lead) {
            break;
        }
        if (in == lead) {
            return itemOf(line, items);
        }
    }
    return std::nullopt;
}

/// The nearest item above that is not further in than this
std::optional<Item> above(QTextBlock block, int lead, const QRegularExpression& items) {
    for (int n = 0; n < FAR && block.previous().isValid(); ++n) {
        block = block.previous();
        if (const auto item = itemOf(block.text(), items); item && item->lead <= lead) {
            return item;
        }
        if (!block.text().trimmed().isEmpty() && leadOf(block.text()) == 0) {
            break;
        }
    }
    return std::nullopt;
}

void setLead(QTextDocument& document, const QTextBlock& block, int lead) {
    QTextCursor c(&document);
    c.setPosition(block.position());
    const int now = leadOf(block.text());
    if (now > lead) {
        c.setPosition(block.position() + now - lead, QTextCursor::KeepAnchor);
        c.removeSelectedText();
    } else {
        c.insertText(QString(lead - now, u' '));
    }
}

bool isWord(QChar c) { return c.isLetterOrNumber() || c == u'_'; }
}  // namespace

const QRegularExpression& plainItems() {
    static const QRegularExpression items(QStringLiteral("^(\\s*)([-*+]|\\d{1,9}[.)]) +"));
    return items;
}

void renumber(QTextDocument& document, int line, const QRegularExpression& items, qint64 start) {
    const QTextBlock from = document.findBlockByNumber(line);
    const auto first = itemOf(from.text(), items);
    if (!first || first->number < 0) {
        return;
    }
    // The last number of each list that goes on here, by how far in it is
    std::map<int, qint64> last;
    int out = first->lead + 1, empty = 0;
    QTextBlock b = from.previous();
    for (int n = 0; n < FAR && b.isValid() && out > 0; ++n, b = b.previous()) {
        const QString text = b.text();
        if (text.trimmed().isEmpty()) {
            if (++empty > 1) {
                break;
            }
            continue;
        }
        empty = 0;
        const int in = leadOf(text);
        if (in >= out) {
            continue;
        }
        out = in;
        if (const auto item = itemOf(text, items); item && item->number >= 0) {
            last[in] = item->number;
        }
    }
    QTextCursor c(&document);
    c.beginEditBlock();
    empty = 0;
    b = from;
    for (int n = 0; n < FAR && b.isValid(); ++n, b = b.next()) {
        const QString text = b.text();
        if (text.trimmed().isEmpty()) {
            if (++empty > 1) {
                break;
            }
            continue;
        }
        empty = 0;
        const int in = leadOf(text);
        last.erase(last.upper_bound(in), last.end());
        const auto item = itemOf(text, items);
        if (!item || item->number < 0) {
            last.erase(in);
            if (in == 0) {
                break;  // (the list is over)
            }
            continue;
        }
        const auto known = last.find(in);
        qint64 number = item->number;
        if (known != last.end()) {
            number = known->second + 1;
        } else if (b == from && (start >= 0 || item->lead > 0)) {
            number = start >= 0 ? start : 1;
        }
        if (number != item->number) {
            c.setPosition(b.position() + in);
            c.setPosition(b.position() + in + item->digits, QTextCursor::KeepAnchor);
            c.insertText(QString::number(number));
        }
        last[in] = number;
    }
    c.endEditBlock();
}

qint64 numberIn(const QTextDocument& document, int line, const QRegularExpression& items) {
    const auto item = itemOf(document.findBlockByNumber(line).text(), items);
    return item ? item->number : -1;
}

Selection moveItems(QTextDocument& document, Selection s, bool down, const QRegularExpression& items) {
    const int top = document.findBlock(std::min(s.anchor, s.caret)).blockNumber() - (down ? 0 : 1);
    const qint64 first = top < 0 ? -1 : numberIn(document, top, items), second = numberIn(document, top + 1, items);
    QTextCursor a(&document), b(&document), c(&document);
    c.beginEditBlock();
    const Selection now = moveLines(document, s, down);
    a.setPosition(now.anchor);
    b.setPosition(now.caret);
    if (first >= 0 && first != second && !(now == s)) {
        renumber(document, top, items, first);
    }
    c.endEditBlock();
    return {a.position(), b.position()};
}

Selection deleteItems(QTextDocument& document, Selection s, const QRegularExpression& items) {
    const int top = document.findBlock(std::min(s.anchor, s.caret)).blockNumber();
    const qint64 first = numberIn(document, top, items);
    QTextCursor at(&document), c(&document);
    c.beginEditBlock();
    at.setPosition(deleteLines(document, s).caret);
    if (first >= 0 && numberIn(document, top, items) != first && at.blockNumber() == top) {
        renumber(document, top, items, first);
    }
    c.endEditBlock();
    return {at.position(), at.position()};
}

Selection newLine(QTextDocument& document, Selection s, int step, const QRegularExpression& items,
                  const QString& deeperAfter) {
    QTextCursor c(&document);
    c.beginEditBlock();
    c.setPosition(s.anchor);
    c.setPosition(s.caret, QTextCursor::KeepAnchor);
    c.removeSelectedText();
    const QTextBlock block = c.block();
    const QString text = block.text().left(c.positionInBlock());
    const auto item = itemOf(text, items);
    if (item && item->length == text.size() && c.atBlockEnd()) {
        // An item without text: one level out, or the list ends
        const auto outer = item->lead > 0 ? above(block, item->lead - 1, items) : std::nullopt;
        c.setPosition(block.position(), QTextCursor::KeepAnchor);
        c.insertText(outer ? QString(outer->lead, u' ') + outer->mark + u' ' : QString());
        if (outer) {
            renumber(document, c.blockNumber(), items);
        }
        c.endEditBlock();
        return {c.position(), c.position()};
    }
    const QString lead = text.left(leadOf(text));
    QString next = u'\n' + lead;
    const QString trimmed = text.trimmed();
    if (item) {
        const auto one = before(block, item->lead, items);
        const bool same = item->number >= 0 && one && one->number == item->number;  // ("1." before each)
        QString mark = item->mark;
        mark.replace(QLatin1String("[x]"), QLatin1String("[ ]"), Qt::CaseInsensitive);
        c.insertText(next + mark + text.mid(item->lead + item->mark.size(),
                                            item->length - item->lead - item->mark.size()));
        if (item->number >= 0 && !same) {
            renumber(document, c.blockNumber(), items);
        }
        c.endEditBlock();
        return {c.position(), c.position()};
    }
    if (!trimmed.isEmpty() && deeperAfter.contains(trimmed.back())) {
        next += source::stepOf(step);
        const QChar after = document.characterAt(c.position());
        if (after == u')' || after == u']' || after == u'}') {
            // Between a pair of brackets: the closing one gets a line of its own
            c.insertText(next);
            const int caret = c.position();
            c.insertText(u'\n' + lead);
            c.endEditBlock();
            return {caret, caret};
        }
    }
    c.insertText(next);
    c.endEditBlock();
    return {c.position(), c.position()};
}

std::optional<Selection> nestItems(QTextDocument& document, Selection s, bool deeper, int step,
                                   const QRegularExpression& items) {
    const int from = std::min(s.anchor, s.caret), to = std::max(s.anchor, s.caret);
    const QTextBlock first = document.findBlock(from);
    const auto item = itemOf(first.text(), items);
    if (!item) {
        return std::nullopt;
    }
    QTextBlock last = document.findBlock(to);
    if (to > from && last.position() == to && last != first) {
        last = last.previous();
    }
    if (last == first && deeper && from - first.position() > item->length) {
        return std::nullopt;  // (in its text: spaces)
    }
    const auto parent = above(first, deeper ? item->lead : item->lead - 1, items);
    int by = 0;
    if (deeper) {
        if (!parent || parent->lead < item->lead) {
            return s;  // (the first of its list: nothing to be an item of)
        }
        by = std::max(step, parent->length - parent->lead);
    } else {
        by = (parent ? parent->lead : 0) - item->lead;
    }
    // (the ends as cursors: they move with the text)
    QTextCursor a(&document), b(&document), c(&document);
    a.setPosition(s.anchor);
    b.setPosition(s.caret);
    c.beginEditBlock();
    const int end = last.blockNumber();
    for (int n = first.blockNumber(); n <= end; ++n) {
        const QTextBlock line = document.findBlockByNumber(n);
        if (!line.text().trimmed().isEmpty()) {
            setLead(document, line, std::max(0, leadOf(line.text()) + by));
        }
    }
    renumber(document, first.blockNumber(), items);
    // (those it left: they count on without it)
    if (deeper && end + 1 < document.blockCount()) {
        const QTextBlock next = document.findBlockByNumber(end + 1);
        if (const auto after = itemOf(next.text(), items); after && after->lead <= item->lead) {
            renumber(document, end + 1, items);
        }
    }
    c.endEditBlock();
    return Selection{a.position(), b.position()};
}

std::optional<Selection> typePaired(QTextDocument& document, Selection s, QChar sign, const Pairs& pairs) {
    const qsizetype opens = pairs.open.indexOf(sign), closes = pairs.close.indexOf(sign);
    const bool quote = pairs.quotes.contains(sign);
    QTextCursor c(&document);
    if (s.anchor != s.caret) {
        if (opens < 0 && !quote && !pairs.around.contains(sign)) {
            return std::nullopt;
        }
        const int from = std::min(s.anchor, s.caret), to = std::max(s.anchor, s.caret);
        c.beginEditBlock();
        c.setPosition(to);
        c.insertText(opens < 0 ? sign : pairs.close[opens]);
        c.setPosition(from);
        c.insertText(sign);
        c.endEditBlock();
        return Selection{s.anchor + 1, s.caret + 1};
    }
    if (opens < 0 && closes < 0 && !quote) {
        return std::nullopt;
    }
    const QTextBlock block = document.findBlock(s.caret);
    const QString line = block.text();
    const int at = s.caret - block.position();
    const QChar previous = at > 0 ? line[at - 1] : QChar(), next = at < line.size() ? line[at] : QChar();
    if (next == sign && (closes >= 0 ? line.count(sign) >= line.count(pairs.open[closes]) :
                                       quote && line.count(sign) % 2 == 0)) {
        return Selection{s.caret + 1, s.caret + 1};  // over the half that is there
    }
    const bool room = next.isNull() || next.isSpace() || pairs.close.contains(next) ||
                      QStringLiteral(".,;:!?").contains(next) || (pairs.quotes.contains(next) && !quote);
    if (closes >= 0 || !room || previous == u'\\' ||
        (quote && (isWord(previous) || previous == sign || line.count(sign) % 2 != 0))) {
        return std::nullopt;
    }
    c.setPosition(s.caret);
    c.insertText(QString(sign) + (quote ? sign : pairs.close[opens]));
    return Selection{s.caret + 1, s.caret + 1};
}

std::optional<Selection> erasePair(QTextDocument& document, Selection s, const Pairs& pairs) {
    if (s.anchor != s.caret || s.caret == 0) {
        return std::nullopt;
    }
    const QChar previous = document.characterAt(s.caret - 1), next = document.characterAt(s.caret);
    const qsizetype opens = pairs.open.indexOf(previous);
    if (opens >= 0 ? next != pairs.close[opens] : !(pairs.quotes.contains(previous) && next == previous)) {
        return std::nullopt;
    }
    QTextCursor c(&document);
    c.setPosition(s.caret - 1);
    c.setPosition(s.caret + 1, QTextCursor::KeepAnchor);
    c.removeSelectedText();
    return Selection{s.caret - 1, s.caret - 1};
}

bool isAddress(const QString& text) {
    static const QRegularExpression address(QStringLiteral("^(https?://|mailto:)[^\\s<>\"]+$"),
                                            QRegularExpression::CaseInsensitiveOption);
    return address.match(text).hasMatch();
}

Counts count(const QString& text) {
    Counts n;
    bool inWord = false, counted = false;
    for (qsizetype i = 0; i < text.size(); ++i) {
        const QChar c = text[i];
        if (c != u'\n' && !c.isLowSurrogate()) {
            ++n.characters;
        }
        if (c.isSpace()) {
            inWord = counted = false;
            continue;
        }
        inWord = true;
        if (inWord && !counted && (c.isLetterOrNumber() || c.isHighSurrogate())) {
            counted = true;  // (a mark alone, "=" or "-", is no word)
            ++n.words;
        }
    }
    return n;
}

}  // namespace xqt::source
