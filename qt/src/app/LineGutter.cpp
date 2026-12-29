#include "LineGutter.h"

#include <QAbstractTextDocumentLayout>
#include <QFontMetricsF>
#include <QPainter>
#include <QTextBlock>
#include <QTextLayout>

namespace xqt {

namespace {
constexpr qreal MARK = 8;    ///< the marks' width, at the left
constexpr qreal MARGIN = 6;  ///< beside the numbers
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

void LineGutter::measure() {
    const int lines = text() ? text()->blockCount() : 1;
    const qreal digits = std::max<qsizetype>(2, QString::number(lines).size());
    const qreal now = std::ceil(MARK + digits * QFontMetricsF(face).horizontalAdvance(u'0') + 2 * MARGIN);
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

void LineGutter::paint(QPainter* p) {
    const QTextDocument* d = text();
    if (!d) {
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
        p->drawText(QRectF(0, y, QQuickItem::width() - MARGIN, line), Qt::AlignRight | Qt::AlignVCenter,
                    QString::number(n + 1));
    }
}

}  // namespace xqt
