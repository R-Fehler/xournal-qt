/*
 * xournal-qt: at the right edge of a source, where in the whole text it was changed (qt/docs/features/text-changes.md):
 * a tick for each place, in the colours of the bars in the margin.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QPointer>
#include <QQuickPaintedItem>
#include <QQuickTextDocument>

#include "SourceDocument.h"

namespace xqt {

class ChangeTicks: public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QQuickTextDocument* source READ source WRITE setSource NOTIFY changed)
    Q_PROPERTY(xqt::SourceDocument* document READ document WRITE setDocument NOTIFY changed)

public:
    explicit ChangeTicks(QQuickItem* parent = nullptr);
    void paint(QPainter* painter) override;
    QQuickTextDocument* source() const { return quick; }
    void setSource(QQuickTextDocument* source);
    SourceDocument* document() const { return shown; }
    void setDocument(SourceDocument* document);

Q_SIGNALS:
    void changed();

private:
    QPointer<QQuickTextDocument> quick;
    QPointer<SourceDocument> shown;
};

}  // namespace xqt
