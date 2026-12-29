#include "SourceBackdrop.h"

#include <QAbstractTextDocumentLayout>
#include <QPainter>
#include <QTextBlock>
#include <QTextLayout>
#include <algorithm>

#include "editor/SourceEdit.h"

namespace xqt {

SourceBackdrop::SourceBackdrop(QQuickItem* parent): QQuickPaintedItem(parent) {
    connect(this, &SourceBackdrop::changed, this, [this] { update(); });
}

void SourceBackdrop::setDocument(SourceDocument* document) {
    if (shown == document) {
        return;
    }
    if (shown) {
        disconnect(shown, nullptr, this, nullptr);
    }
    shown = document;
    if (shown) {
        connect(shown, &SourceDocument::hitsChanged, this, [this] { update(); });
    }
    Q_EMIT changed();
}

void SourceBackdrop::paint(QPainter* p) {
    const QTextDocument* d = quick ? quick->textDocument() : nullptr;
    if (!d || !shown) {
        return;
    }
    const auto& hits = shown->hits();
    const auto brackets = position < 0 ? std::nullopt : source::bracketsAt(*d, position);
    if (hits.empty() && !brackets) {
        return;
    }
    p->setPen(Qt::NoPen);
    p->setRenderHint(QPainter::Antialiasing);
    const auto draw = [&](const QTextBlock& b, const QRectF& r, int from, int to, const QColor& color) {
        for (int i = 0; b.layout() && i < b.layout()->lineCount(); ++i) {
            const QTextLine line = b.layout()->lineAt(i);
            const int a = std::max(from, line.textStart()), e = std::min(to, line.textStart() + line.textLength());
            if (a < e) {
                const qreal x = line.cursorToX(a), w = line.cursorToX(e) - x;
                p->setBrush(color);
                p->drawRoundedRect(QRectF(left + r.left() + x, top - offset + r.top() + line.y(), w, line.height()), 2,
                                   2);
            }
        }
    };
    const int first = d->documentLayout()->hitTest(QPointF(0, std::max(0.0, offset - top)), Qt::FuzzyHit);
    for (QTextBlock b = d->findBlock(std::max(0, first)); b.isValid(); b = b.next()) {
        const QRectF r = d->documentLayout()->blockBoundingRect(b);
        if (r.top() + top - offset > height()) {
            break;
        }
        const int start = b.position(), end = start + b.length();
        auto hit = std::lower_bound(hits.begin(), hits.end(), start,
                                    [](const std::pair<int, int>& h, int at) { return h.second <= at; });
        for (; hit != hits.end() && hit->first < end; ++hit) {
            draw(b, r, hit->first - start, hit->second - start, QColor("#ffe58f"));
        }
        if (brackets) {
            for (const int at: {brackets->first, brackets->second}) {
                if (at >= start && at < end) {
                    draw(b, r, at - start, at - start + 1, QColor("#c6dafc"));
                }
            }
        }
    }
}

}  // namespace xqt
