/*
 * xournal-qt: what is behind the letters of a source (SourceEditor.qml): all hits of the search, and the bracket at the
 * cursor with its other half. As high as the view, it draws the lines that are in it.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QPointer>
#include <QQuickPaintedItem>
#include <QQuickTextDocument>

#include "SourceDocument.h"

namespace xqt {

class SourceBackdrop: public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QQuickTextDocument* source MEMBER quick NOTIFY changed)
    Q_PROPERTY(xqt::SourceDocument* document READ document WRITE setDocument NOTIFY changed)
    /// How far the source is scrolled, and the room around it
    Q_PROPERTY(qreal scrolled MEMBER offset NOTIFY changed)
    Q_PROPERTY(qreal topPadding MEMBER top NOTIFY changed)
    Q_PROPERTY(qreal leftPadding MEMBER left NOTIFY changed)
    /// The cursor's position (-1: no brackets are shown)
    Q_PROPERTY(int cursor MEMBER position NOTIFY changed)

public:
    explicit SourceBackdrop(QQuickItem* parent = nullptr);
    void paint(QPainter* painter) override;
    SourceDocument* document() const { return shown; }
    void setDocument(SourceDocument* document);

Q_SIGNALS:
    void changed();

private:
    QPointer<QQuickTextDocument> quick;
    QPointer<SourceDocument> shown;
    qreal offset = 0, top = 0, left = 0;
    int position = -1;
};

}  // namespace xqt
