/*
 * xournal-qt: the line numbers beside a source (qt/docs/features/typst.md, "Writing"): those of the lines in view, a
 * long line that is wrapped has one. A line with an error or a warning has a mark; the line of the cursor is darker.
 * At the right edge a bar for lines that were changed (qt/docs/features/text-changes.md), a wedge where lines went.
 *
 * It is as high as the view and draws itself for a scroll position, so a long source needs no big picture.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QColor>
#include <QFont>
#include <QPointer>
#include <QQuickPaintedItem>
#include <QQuickTextDocument>
#include <QTextDocument>

#include "SourceDocument.h"

namespace xqt {

class LineGutter: public QQuickPaintedItem {
    Q_OBJECT
    /// The source (a TextArea's textDocument), and its marked lines
    Q_PROPERTY(QQuickTextDocument* source READ source WRITE setSource NOTIFY changed)
    Q_PROPERTY(xqt::SourceDocument* document READ document WRITE setDocument NOTIFY changed)
    /// How far the source is scrolled, and the room above its first line
    Q_PROPERTY(qreal scrolled READ scrolled WRITE setScrolled NOTIFY changed)
    Q_PROPERTY(qreal topPadding READ topPadding WRITE setTopPadding NOTIFY changed)
    /// The cursor's position in the source
    Q_PROPERTY(int cursor READ cursor WRITE setCursor NOTIFY changed)
    Q_PROPERTY(QFont font READ font WRITE setFont NOTIFY changed)
    /// The numbers, and the bars of the changes, are shown
    Q_PROPERTY(bool numbers MEMBER showNumbers WRITE setNumbers NOTIFY changed)
    Q_PROPERTY(bool changes MEMBER showChanges WRITE setChanges NOTIFY changed)
    /// The height the mouse is at, on the bars (-1: elsewhere): the one there is wider
    Q_PROPERTY(qreal pointed MEMBER mouse WRITE setPointed NOTIFY changed)
    /// The width they need
    Q_PROPERTY(qreal needed READ needed NOTIFY neededChanged)

public:
    explicit LineGutter(QQuickItem* parent = nullptr);
    void paint(QPainter* painter) override;

    QQuickTextDocument* source() const { return quick; }
    void setSource(QQuickTextDocument* source);
    SourceDocument* document() const { return marked; }
    void setDocument(SourceDocument* document);
    qreal scrolled() const { return offset; }
    void setScrolled(qreal y);
    qreal topPadding() const { return top; }
    void setTopPadding(qreal y);
    int cursor() const { return position; }
    void setCursor(int cursor);
    QFont font() const { return face; }
    void setFont(const QFont& font);
    qreal needed() const { return width; }

    /// The line (from 0) at a height of this item, and where it begins in the text; -1: none
    Q_INVOKABLE int lineAt(qreal y) const;
    Q_INVOKABLE int startOf(int line) const;
    Q_INVOKABLE int lineOf(int position) const;
    /// The change there (SourceChanges::at); {}: none
    Q_INVOKABLE QVariantMap changeAt(qreal y) const;
    void setNumbers(bool on);
    void setChanges(bool on);
    void setPointed(qreal y);

Q_SIGNALS:
    void changed();
    void neededChanged();

private:
    QTextDocument* text() const { return quick ? quick->textDocument() : nullptr; }
    void measure();
    void paintChanges(QPainter* painter) const;

    QPointer<QQuickTextDocument> quick;
    QPointer<SourceDocument> marked;
    qreal offset = 0, top = 0, width = 0;
    int position = 0;
    bool showNumbers = true, showChanges = true;
    qreal mouse = -1;
    QFont face;
};

}  // namespace xqt
