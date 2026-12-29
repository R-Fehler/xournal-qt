/*
 * xournal-qt: a TeX formula in the scene (MicroTeX, markdown/MdMath), with a cursor that can be put at its places.
 *
 * Rules without width in the colours from `markColor` on are marks: they are not drawn, they say where the places 0, 1,
 * 2… of the cursor are (calc/CalcFormula.h writes them).
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <memory>
#include <vector>

#include <QColor>
#include <QQuickPaintedItem>
#include <QString>

namespace xqt {

namespace md::math {
struct Formula;
}

class FormulaItem: public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QString tex MEMBER tex WRITE setTex NOTIFY laidOut)
    Q_PROPERTY(qreal pixelSize MEMBER wanted WRITE setPixelSize NOTIFY laidOut)
    /// The room it has (0: any): a wider or higher formula is laid out smaller
    Q_PROPERTY(qreal maxWidth MEMBER maxWidth WRITE setMaxWidth NOTIFY laidOut)
    Q_PROPERTY(qreal maxHeight MEMBER maxHeight WRITE setMaxHeight NOTIFY laidOut)
    Q_PROPERTY(QColor color MEMBER color WRITE setColor NOTIFY colorChanged)
    Q_PROPERTY(bool display MEMBER display WRITE setDisplay NOTIFY laidOut)
    /// The place the cursor is shown at (-1: none), and whether it is shown now (it blinks: the owner's timer)
    Q_PROPERTY(int place MEMBER place WRITE setPlace NOTIFY placeChanged)
    Q_PROPERTY(bool cursorShown MEMBER cursorShown WRITE setCursorShown NOTIFY placeChanged)
    Q_PROPERTY(QColor cursorColor MEMBER cursorColor WRITE setCursorColor NOTIFY colorChanged)
    /// Where the cursor is (the item's coordinates; to scroll it into view)
    Q_PROPERTY(QRectF cursorRect READ cursorRect NOTIFY placeChanged)
    Q_PROPERTY(bool ok READ isOk NOTIFY laidOut)

public:
    explicit FormulaItem(QQuickItem* parent = nullptr);

    void paint(QPainter* painter) override;

    void setTex(const QString& t);
    void setPixelSize(qreal s);
    void setMaxWidth(qreal w);
    void setMaxHeight(qreal h);
    void setColor(const QColor& c);
    void setDisplay(bool on);
    void setPlace(int p);
    void setCursorShown(bool on);
    void setCursorColor(const QColor& c);
    QRectF cursorRect() const;
    bool isOk() const;

    /// The place nearest to a point of the item (-1: the formula has no marks).
    Q_INVOKABLE int placeAt(qreal x, qreal y) const;

    static constexpr quint32 MARK_COLOR = 0xe00000;
    static constexpr int MAX_PLACES = 4000;
    static constexpr quint32 EMPTY_BOX = 0x010000;  ///< added: an empty box is drawn at the mark

Q_SIGNALS:
    void laidOut();
    void colorChanged();
    void placeChanged();

protected:
    void itemChange(ItemChange change, const ItemChangeData& data) override;

private:
    void layOut();
    void measure();
    qreal deviceScale() const;
    struct Mark {
        double x = 0;
        double y = 0;      ///< the baseline there (em)
        double scale = 1;  ///< of the text there (an exponent's is smaller)
        bool emptyBox = false;
    };

    QString tex;
    qreal wanted = 20;
    qreal size = 20;  ///< it is drawn at (`wanted`, or smaller to fit)
    qreal maxWidth = 0;
    qreal maxHeight = 0;
    QColor color = Qt::black;
    QColor cursorColor = QColor(0x1a, 0x73, 0xe8);
    bool display = true;
    int place = -1;
    bool cursorShown = true;
    std::shared_ptr<const md::math::Formula> formula;
    std::vector<Mark> marks;
};

}  // namespace xqt
