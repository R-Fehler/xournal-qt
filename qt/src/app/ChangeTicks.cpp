#include "ChangeTicks.h"

#include <QAbstractTextDocumentLayout>
#include <QPainter>
#include <QTextBlock>
#include <algorithm>

#include "SourceChanges.h"

namespace xqt {

ChangeTicks::ChangeTicks(QQuickItem* parent): QQuickPaintedItem(parent) {}

void ChangeTicks::setSource(QQuickTextDocument* source) {
    if (quick == source) {
        return;
    }
    if (quick && quick->textDocument()) {
        disconnect(quick->textDocument()->documentLayout(), nullptr, this, nullptr);
    }
    quick = source;
    if (quick && quick->textDocument()) {
        connect(quick->textDocument()->documentLayout(), &QAbstractTextDocumentLayout::documentSizeChanged, this, [this] { update(); });
    }
    update();
    Q_EMIT changed();
}

void ChangeTicks::setDocument(SourceDocument* document) {
    if (shown == document) {
        return;
    }
    if (shown) {
        disconnect(shown->changes(), nullptr, this, nullptr);
    }
    shown = document;
    if (shown) {
        connect(shown->changes(), &SourceChanges::changed, this, [this] { update(); });
    }
    update();
    Q_EMIT changed();
}

void ChangeTicks::paint(QPainter* p) {
    const QTextDocument* d = quick ? quick->textDocument() : nullptr;
    if (!d || !shown || shown->changes()->marks().empty()) {
        return;
    }
    const auto* layout = d->documentLayout();
    const qreal all = std::max(1.0, layout->documentSize().height()), scale = height() / all;
    const int last = d->blockCount() - 1;
    p->setPen(Qt::NoPen);
    for (const auto& m: shown->changes()->marks()) {
        const qreal from = layout->blockBoundingRect(d->findBlockByNumber(std::min(m.line, last))).top();
        const qreal to = m.count == 0 ? from : layout->blockBoundingRect(d->findBlockByNumber(std::min(m.line + m.count - 1, last))).bottom();
        const qreal tick = std::max(3.0, (to - from) * scale);
        p->setBrush(m.unsaved ? QColor("#f29900") : QColor("#34a853"));
        p->drawRect(QRectF(0, std::min(from * scale, height() - tick), width(), tick));
    }
}

}  // namespace xqt
