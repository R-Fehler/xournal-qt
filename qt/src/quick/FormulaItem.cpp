#include "FormulaItem.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include <QPainter>
#include <QPainterPath>
#include <QQuickWindow>

#include "MdMath.h"

namespace xqt {

using Shape = md::math::Formula::Shape;

namespace {
constexpr double MARK_HEIGHT = 0.4;  ///< of a mark at the size 1 (calc::Formula::MARK_HEIGHT)
constexpr double PADDING = 0.08;     ///< em around the formula (the cursor at its ends, slanted letters)
constexpr double CURSOR_ABOVE = 0.85;
constexpr double CURSOR_BELOW = 0.22;

int markOf(const Shape& s) {
    const quint32 rgb = s.color & 0xffffff & ~FormulaItem::EMPTY_BOX;
    return s.color != 0 && rgb >= FormulaItem::MARK_COLOR && rgb <= FormulaItem::MARK_COLOR + FormulaItem::MAX_PLACES ?
                   static_cast<int>(rgb - FormulaItem::MARK_COLOR) :
                   -1;
}
}  // namespace

// Its picture has the screen's pixels (measure()). Not smoothed: where the item lies between two pixels, all of it is shown
// at the nearer one, and stays sharp.
FormulaItem::FormulaItem(QQuickItem* parent): QQuickPaintedItem(parent) {
    setAntialiasing(true);
    setSmooth(false);
}

qreal FormulaItem::deviceScale() const { return window() ? window()->effectiveDevicePixelRatio() : 1.0; }

void FormulaItem::itemChange(ItemChange change, const ItemChangeData& data) {
    QQuickPaintedItem::itemChange(change, data);
    if (change == ItemDevicePixelRatioHasChanged || (change == ItemSceneChange && data.window)) {
        measure();
    }
}

bool FormulaItem::isOk() const { return formula && formula->ok; }

void FormulaItem::setTex(const QString& t) {
    if (tex != t) {
        tex = t;
        layOut();
    }
}
void FormulaItem::setPixelSize(qreal s) {
    if (wanted != s) {
        wanted = s;
        measure();
    }
}
void FormulaItem::setMaxWidth(qreal w) {
    if (maxWidth != w) {
        maxWidth = w;
        measure();
    }
}
void FormulaItem::setMaxHeight(qreal h) {
    if (maxHeight != h) {
        maxHeight = h;
        measure();
    }
}
void FormulaItem::setDisplay(bool on) {
    if (display != on) {
        display = on;
        layOut();
    }
}
void FormulaItem::setColor(const QColor& c) {
    if (color != c) {
        color = c;
        update();
        Q_EMIT colorChanged();
    }
}
void FormulaItem::setCursorColor(const QColor& c) {
    if (cursorColor != c) {
        cursorColor = c;
        update();
        Q_EMIT colorChanged();
    }
}
void FormulaItem::setPlace(int p) {
    if (place != p) {
        place = p;
        update();
        Q_EMIT placeChanged();
    }
}
void FormulaItem::setCursorShown(bool on) {
    if (cursorShown != on) {
        cursorShown = on;
        update();
        Q_EMIT placeChanged();
    }
}

void FormulaItem::layOut() {
    formula = tex.isEmpty() ? nullptr : md::math::formula(tex.toStdString(), display);
    marks.clear();
    if (isOk()) {
        for (const Shape& s: formula->shapes) {
            const int n = markOf(s);
            if (n < 0 || s.points.size() < 2) {
                continue;
            }
            if (marks.size() <= static_cast<size_t>(n)) {
                marks.resize(static_cast<size_t>(n) + 1);
            }
            // (a rule is a line through its middle, as wide as the rule is high)
            marks[static_cast<size_t>(n)] = {s.points[0], s.points[1] + s.lineWidth / 2.0, s.lineWidth / MARK_HEIGHT,
                                              (s.color & EMPTY_BOX) != 0};
        }
    }
    measure();
}

void FormulaItem::measure() {
    if (isOk()) {
        const double w = formula->width + 2 * PADDING;
        const double h = formula->ascent + formula->descent + 2 * PADDING;
        const double dpr = deviceScale();
        size = wanted;
        size = maxWidth > 0 ? std::min(size, maxWidth / w) : size;
        size = maxHeight > 0 ? std::min(size, maxHeight / h) : size;
        const auto whole = [dpr](double v) { return std::ceil(v * dpr - 0.01) / dpr; };
        setImplicitSize(whole(w * size), whole(h * size));
    } else {
        setImplicitSize(0, 0);
    }
    update();
    Q_EMIT laidOut();
    Q_EMIT placeChanged();
}

QRectF FormulaItem::cursorRect() const {
    if (!isOk() || place < 0 || static_cast<size_t>(place) >= marks.size()) {
        return {};
    }
    const Mark& m = marks[static_cast<size_t>(place)];
    const double left = PADDING * size;
    const double baseline = (PADDING + formula->ascent) * size;
    const double w = std::max(1.5, 0.06 * size);
    return {left + m.x * size - w / 2, baseline + (m.y - CURSOR_ABOVE * m.scale) * size, w,
            (CURSOR_ABOVE + CURSOR_BELOW) * m.scale * size};
}

int FormulaItem::placeAt(qreal x, qreal y) const {
    if (!isOk()) {
        return -1;
    }
    const double ex = x / size - PADDING;
    const double ey = y / size - PADDING - formula->ascent;
    int best = -1;
    double nearest = std::numeric_limits<double>::max();
    for (size_t i = 0; i < marks.size(); ++i) {
        const Mark& m = marks[i];
        const double dy = std::max({0.0, m.y - 0.7 * m.scale - ey, ey - m.y});  // (0 beside the text there)
        const double d = std::hypot(ex - m.x, 1.5 * dy);
        if (d < nearest) {
            nearest = d;
            best = static_cast<int>(i);
        }
    }
    return best;
}

void FormulaItem::paint(QPainter* p) {
    if (!isOk()) {
        return;
    }
    p->setRenderHint(QPainter::Antialiasing);
    p->save();
    // TeX's thin lines fade on a screen with few pixels: small letters get a little more weight
    const double pixels = size * deviceScale();
    const double bolder = std::clamp((30.0 - pixels) / 14.0, 0.0, 1.0) * 0.35 / std::max(1.0, pixels);
    p->translate(PADDING * size, (PADDING + formula->ascent) * size);
    p->scale(size, size);
    for (const Shape& s: formula->shapes) {
        if (markOf(s) >= 0) {
            continue;
        }
        QPainterPath path;
        path.setFillRule(Qt::WindingFill);
        size_t at = 0;
        const auto point = [&] {
            const QPointF q(s.points[at], s.points[at + 1]);
            at += 2;
            return q;
        };
        for (const auto op: s.ops) {
            switch (op) {
                case Shape::Move: path.moveTo(point()); break;
                case Shape::Line: path.lineTo(point()); break;
                case Shape::Curve: {
                    const QPointF a = point();
                    const QPointF b = point();
                    path.cubicTo(a, b, point());
                    break;
                }
                case Shape::Close: path.closeSubpath(); break;
            }
        }
        const QColor c = s.color == 0 ? color : QColor::fromRgba(s.color);
        if (s.stroke) {
            QPen pen(c, s.lineWidth, Qt::SolidLine, s.cap == 1 ? Qt::RoundCap : s.cap == 2 ? Qt::SquareCap : Qt::FlatCap,
                     s.join == 1 ? Qt::RoundJoin : s.join == 2 ? Qt::BevelJoin : Qt::MiterJoin);
            p->strokePath(path, pen);
        } else {
            p->fillPath(path, c);
            if (bolder > 0) {
                p->strokePath(path, QPen(c, bolder, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
            }
        }
    }
    for (const Mark& m: marks) {
        if (m.emptyBox) {
            QColor c = color;
            c.setAlphaF(0.45F);
            p->setPen(QPen(c, 0.045));
            p->drawRoundedRect(QRectF(m.x + 0.05 * m.scale, m.y - 0.66 * m.scale, 0.42 * m.scale, 0.68 * m.scale), 0.05, 0.05);
        }
    }
    p->restore();
    if (cursorShown) {
        const QRectF r = cursorRect();
        if (r.isValid()) {
            p->fillRect(r, cursorColor);
        }
    }
}

}  // namespace xqt
