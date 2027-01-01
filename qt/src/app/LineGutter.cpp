#include "LineGutter.h"

#include <QAbstractTextDocumentLayout>
#include <QFontMetricsF>
#include <QPainter>
#include <QTextBlock>
#include <QTextLayout>
#include <algorithm>

#include "SourceChanges.h"

namespace xqt {

namespace {
constexpr qreal MARK = 8;    ///< the marks' width, at the left
constexpr qreal MARGIN = 6;  ///< beside the numbers
constexpr qreal BAR = 3;     ///< a changed line's bar, at the right
constexpr qreal ALONE = 10;  ///< the width without numbers
}  // namespace

LineGutter::LineGutter(QQuickItem* parent): QQuickPaintedItem(parent) { measure(); }

void LineGutter::setSource(QQuickTextDocument* source) {
    if (quick == source) {
        return;
    }
    if (QTextDocument* before = text()) {
        disconnect(before, nullptr, this, nullptr);
    }
    quick = source;
    if (QTextDocument* d = text()) {
        connect(d, &QTextDocument::contentsChanged, this, [this] {
            measure();
            update();
        });
        connect(d, &QTextDocument::blockCountChanged, this, &LineGutter::measure);
        connect(d->documentLayout(), &QAbstractTextDocumentLayout::documentSizeChanged, this, [this] { update(); });
    }
    measure();
    update();
    Q_EMIT changed();
}

void LineGutter::setDocument(SourceDocument* document) {
    if (marked == document) {
        return;
    }
    if (marked) {
        disconnect(marked, nullptr, this, nullptr);
    }
    marked = document;
    if (marked) {
        connect(marked, &SourceDocument::marksChanged, this, [this] { update(); });
        connect(marked->changes(), &SourceChanges::changed, this, [this] { update(); });
    }
    update();
    Q_EMIT changed();
}

void LineGutter::setScrolled(qreal y) {
    if (offset != y) {
        offset = y;
        update();
        Q_EMIT changed();
    }
}
void LineGutter::setTopPadding(qreal y) {
    if (top != y) {
        top = y;
        update();
        Q_EMIT changed();
    }
}
void LineGutter::setCursor(int cursor) {
    if (position != cursor) {
        position = cursor;
        update();
        Q_EMIT changed();
    }
}
void LineGutter::setFont(const QFont& font) {
    if (face != font) {
        face = font;
        measure();
        update();
        Q_EMIT changed();
    }
}

void LineGutter::setNumbers(bool on) {
    if (showNumbers != on) {
        showNumbers = on;
        measure();
        update();
        Q_EMIT changed();
    }
}
void LineGutter::setChanges(bool on) {
    if (showChanges != on) {
        showChanges = on;
        measure();
        update();
        Q_EMIT changed();
    }
}
void LineGutter::setPointed(qreal y) {
    if (mouse != y) {
        mouse = y;
        update();
        Q_EMIT changed();
    }
}

void LineGutter::measure() {
    const int lines = text() ? text()->blockCount() : 1;
    const qreal digits = std::max<qsizetype>(2, QString::number(lines).size());
    const qreal now = showNumbers ? std::ceil(MARK + digits * QFontMetricsF(face).horizontalAdvance(u'0') + 2 * MARGIN + BAR)
                                  : showChanges ? ALONE : 0;
    if (now != width) {
        width = now;
        Q_EMIT neededChanged();
    }
}

int LineGutter::lineAt(qreal y) const {
    const QTextDocument* d = text();
    if (!d) {
        return -1;
    }
    // (the blocks go down the document: halving)
    const qreal at = y + offset - top;
    int low = 0, high = d->blockCount() - 1;
    while (low < high) {
        const int middle = (low + high + 1) / 2;
        const QTextBlock b = d->findBlockByNumber(middle);
        if (d->documentLayout()->blockBoundingRect(b).top() <= at) {
            low = middle;
        } else {
            high = middle - 1;
        }
    }
    return low;
}

int LineGutter::startOf(int line) const {
    const QTextDocument* d = text();
    const QTextBlock b = d ? d->findBlockByNumber(line) : QTextBlock();
    return b.isValid() ? b.position() : -1;
}

QVariantMap LineGutter::changeAt(qreal y) const {
    return showChanges && marked ? marked->changes()->at(lineAt(y)) : QVariantMap();
}

void LineGutter::paintChanges(QPainter* p) const {
    const QTextDocument* d = text();
    const auto& marks = marked->changes()->marks();
    const qreal right = QQuickItem::width() - 1, view = height();
    const auto placeOf = [&](int line) {
        const QRectF r = d->documentLayout()->blockBoundingRect(d->findBlockByNumber(line));
        return std::pair(r.top() + top - offset, r.bottom() + top - offset);
    };
    const int lines = d->blockCount(), first = std::max(0, lineAt(0)), at = mouse < 0 ? -1 : lineAt(mouse);
    p->setPen(Qt::NoPen);
    p->setRenderHint(QPainter::Antialiasing);
    auto m = std::lower_bound(marks.begin(), marks.end(), first,
                              [](const SourceChanges::Mark& a, int line) { return a.line + a.count < line; });
    for (; m != marks.end(); ++m) {
        if (m->line + m->count > lines) {
            break;  // (found for a text that was longer: the next ones come at once)
        }
        p->setBrush(m->unsaved ? QColor("#f29900") : QColor("#34a853"));
        if (m->count == 0) {  // a wedge between two lines
            const qreal y = m->line < lines ? placeOf(m->line).first : placeOf(lines - 1).second;
            if (y > view + 8) {
                break;
            }
            const qreal size = at >= 0 && (at == m->line || at == m->line - 1) ? 7 : 5;
            const QPointF wedge[] = {{right - size - 1, y - size}, {right, y}, {right - size - 1, y + size}};
            p->drawPolygon(wedge, 3);
            continue;
        }
        const qreal from = placeOf(m->line).first, to = placeOf(m->line + m->count - 1).second;
        if (from > view) {
            break;
        }
        const qreal bar = at >= m->line && at < m->line + m->count ? BAR + 3 : BAR;
        const qreal a = std::max(from, -10.0), b = std::min(to, view + 10);
        p->drawRoundedRect(QRectF(right - bar, a + 0.5, bar, b - a - 1), 1.5, 1.5);
    }
}

int LineGutter::lineOf(int position) const { return text() ? text()->findBlock(position).blockNumber() : -1; }

void LineGutter::paint(QPainter* p) {
    const QTextDocument* d = text();
    if (!d) {
        return;
    }
    if (showChanges && marked) {
        paintChanges(p);
    }
    if (!showNumbers) {
        return;
    }
    const QHash<int, int> marks = marked ? marked->markedLines() : QHash<int, int>();
    const int current = d->findBlock(position).blockNumber();
    p->setFont(face);
    const QFontMetricsF metrics(face);
    for (QTextBlock b = d->findBlockByNumber(std::max(0, lineAt(0))); b.isValid(); b = b.next()) {
        const QRectF r = d->documentLayout()->blockBoundingRect(b);
        const qreal y = r.top() + top - offset;
        if (y > height()) {
            break;
        }
        const int n = b.blockNumber();
        const qreal line =
                b.layout() && b.layout()->lineCount() > 0 ? b.layout()->lineAt(0).height() : metrics.height();
        const int mark = marks.value(n);
        if (mark > 0) {
            p->setPen(Qt::NoPen);
            p->setBrush(mark > 1 ? QColor("#d93025") : QColor("#f29900"));
            p->setRenderHint(QPainter::Antialiasing);
            p->drawEllipse(QRectF(2, y + line / 2 - 3, 6, 6));
        }
        p->setPen(mark > 1 ? QColor("#b3261e") : n == current ? QColor("#202124") : QColor("#80868b"));
        p->drawText(QRectF(0, y, QQuickItem::width() - MARGIN - BAR, line), Qt::AlignRight | Qt::AlignVCenter,
                    QString::number(n + 1));
    }
}

}  // namespace xqt
