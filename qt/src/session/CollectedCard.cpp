#include "CollectedCard.h"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <shared_mutex>

#include <QJsonDocument>
#include <QJsonObject>

#include "model/Document.h"
#include "model/Element.h"
#include "model/Font.h"
#include "model/Layer.h"
#include "model/Stroke.h"
#include "model/Text.h"
#include "model/XojPage.h"

#include "DocumentSession.h"
#include "InlineMarkdown.h"
#include "MdBox.h"
#include "StickyNote.h"

using xoj::util::Rectangle;

namespace xqt::collected {

namespace {
std::optional<QJsonObject> markOf(const std::string& data) {
    if (data.find(KEY) == std::string::npos) {
        return std::nullopt;  // (most elements: no parse)
    }
    const QJsonValue v = QJsonDocument::fromJson(QByteArray::fromStdString(data)).object().value(QLatin1String(KEY));
    return v.isObject() ? std::optional(v.toObject()) : std::nullopt;
}

std::string withMark(QJsonObject all, const QJsonObject& mark) {
    all.insert(QLatin1String(KEY), mark);
    return QJsonDocument(all).toJson(QJsonDocument::Compact).toStdString();
}

/// A title as Markdown shows it letter by letter (`alone`: at the start of a line, where "1." would begin a list)
QString escaped(const QString& title, bool alone) {
    const QString special = QStringLiteral("\\`*_[]<>$~|#=&") + (alone ? QStringLiteral("-+.)") : QString());
    QString out;
    for (const QChar c: title.simplified()) {
        if (special.contains(c)) {
            out += QLatin1Char('\\');
        }
        out += c;
    }
    return out;
}

/// How high a text is laid out at a width
double heightAt(const Text& text, double width) {
    md::Style style = md::styleOf(text);
    style.width = width;
    return std::max(md::cachedLayout(text.getText(), style).height, style.size * 1.25);
}
}  // namespace

std::optional<Card> cardOf(const Layer& layer) {
    const Stroke* paper = sticky::paperOf(layer);
    const auto mark = paper ? markOf(paper->getData()) : std::nullopt;
    if (!mark) {
        return std::nullopt;
    }
    bool ok = false;
    const uint32_t rgb = mark->value("color").toString().mid(1).toUInt(&ok, 16);
    return Card{Color(ok ? 0xff000000U | rgb : 0xff9aa0a6U)};
}

bool isCard(const Layer& layer) { return cardOf(layer).has_value(); }

bool isFooter(const Element& element) {
    if (element.getType() != ELEMENT_TEXT) {
        return false;
    }
    const auto mark = markOf(element.getData());
    return mark && mark->value("footer").toBool();
}

Text* footerOf(const Layer& layer) {
    for (const Element* e: layer.getElementsView()) {
        if (isFooter(*e)) {
            return const_cast<Text*>(static_cast<const Text*>(e));
        }
    }
    return nullptr;
}

std::string footerText(const Source& source) {
    QStringList parts{source.title, source.place};
    parts.removeAll(QString());
    const QString said = escaped(parts.join(QStringLiteral(" \u00b7 ")), !source.link);
    return (source.link ? QStringLiteral("[") + said + QStringLiteral("](") + links::write(*source.link) + QLatin1Char(')')
                        : said)
            .toStdString();
}

double textWidth(double cardWidth) {
    return std::max(sticky::MIN_TEXT_WIDTH, cardWidth * TEXT_SHARE - sticky::TEXT_PADDING);
}

Layer* make(double x, double y, double width, const Quote& quote, const Source& source, Color bar) {
    sticky::Look look;
    look.rect = {x, y, std::max(width, MIN_WIDTH), sticky::MIN_SIDE};
    look.color = PAPER;
    Layer* layer = sticky::makeNote(look);
    layer->getElements().front()->setData(
            withMark({}, {{"color", QStringLiteral("#%1").arg(uint32_t(bar) & 0xffffffU, 6, 16, QLatin1Char('0'))}}));
    const double wrap = textWidth(look.rect.width);
    const auto origin = sticky::textOrigin(look);
    const auto add = [&](const std::string& content, const std::string& family, double size, Color color,
                         const std::string& data) {
        auto text = std::make_unique<Text>();
        text->setFont(XojFont(family, size));
        text->setColor(color);
        text->setText(content);
        text->setWrap(wrap);
        text->setData(data);
        text->move(origin.x, origin.y);
        layer->addElement(std::move(text));
    };
    if (!quote.markdown.empty()) {
        add(quote.markdown, quote.family, quote.size, Color(0, 0, 0), {});
    }
    add(footerText(source), quote.family, FOOTER_SIZE, FOOTER_COLOR,
        md::withInlineMark(withMark({{QLatin1String(md::QUIET_LINKS_KEY), true}}, {{"footer", true}})));
    sticky::Look to = look;
    to.rect.height = heightFor(*layer, look.rect.width);
    sticky::applyLook(*layer, look, to);
    return layer;
}

double heightFor(const Layer& card, double width) {
    const auto look = sticky::lookOf(card);
    if (!look) {
        return 0;
    }
    const double wrap = textWidth(width);
    const Text* quote = sticky::textOf(card);
    const Text* footer = nullptr;
    double bottom = sticky::TEXT_PADDING;  // (from the card's top)
    for (const Element* e: card.getElementsView()) {
        if (isFooter(*e)) {
            footer = static_cast<const Text*>(e);
        } else if (e == quote) {
            bottom = std::max(bottom, sticky::TEXT_PADDING + heightAt(*quote, wrap));
        } else if (e->getType() != ELEMENT_STROKE) {
            const auto box = e->getBoundingBox();
            bottom = std::max(bottom, box.y + box.height - look->rect.y);
        }
    }
    if (footer) {
        bottom += (bottom > sticky::TEXT_PADDING ? FOOTER_GAP : 0) + heightAt(*footer, wrap);
    }
    return std::max(sticky::MIN_SIDE, std::ceil(bottom + sticky::TEXT_PADDING));
}

void layOut(Layer& card, const Rectangle<double>& paper) {
    Text* footer = footerOf(card);
    if (!footer) {
        return;
    }
    const double wrap = textWidth(paper.width);
    if (footer->getWrap() != wrap) {
        footer->setWrap(wrap);
    }
    const auto& at = footer->getTransformation().shift;
    const double y = std::max(paper.y, paper.y + paper.height - sticky::TEXT_PADDING - heightAt(*footer, wrap));
    footer->move(paper.x + sticky::TEXT_PADDING - at.x, y - at.y);
}

bool grow(DocumentSession& session, const PageRef& page, Layer& card, double bottom) {
    std::optional<sticky::Look> look;
    sticky::Look to;
    {
        std::shared_lock lock(*session.getDocument());
        look = sticky::lookOf(card);
        if (!look || !isCard(card)) {
            return false;
        }
        to = *look;
        const Text* footer = footerOf(card);
        const double below = (footer ? FOOTER_GAP + heightAt(*footer, textWidth(to.rect.width)) : 0) +
                             sticky::TEXT_PADDING;
        to.rect.height = std::ceil(std::min(bottom + below, page->getHeight()) - to.rect.y);
    }
    if (to.rect.height <= look->rect.height + 0.01) {
        return false;
    }
    sticky::changeLook(*session.getDocument(), page, card, *look, to);
    return true;
}

UndoActionPtr fit(DocumentSession& session, const PageRef& page, Layer& card, double heightBefore, bool tight) {
    std::optional<sticky::Look> now;
    sticky::Look to;
    {
        std::shared_lock lock(*session.getDocument());
        now = sticky::lookOf(card);
        if (!now || !isCard(card)) {
            return nullptr;
        }
        to = *now;
        double height = heightFor(card, now->rect.width);
        if (!tight) {
            height = std::max(height, heightBefore);
        } else {
            // (not lower than what the pen wrote on it)
            for (const Element* e: card.getElementsView()) {
                if (e->getType() == ELEMENT_STROKE && e != sticky::paperOf(card)) {
                    const auto box = e->getBoundingBox();
                    height = std::max(height, std::min(box.y + box.height + 2 - now->rect.y, heightBefore));
                }
            }
        }
        to.rect.height = std::min(height, page->getHeight());
        to.rect.y = std::clamp(now->rect.y, 0.0, page->getHeight() - to.rect.height);
    }
    if (to != *now) {
        sticky::changeLook(*session.getDocument(), page, card, *now, to);
    }
    sticky::Look before = *now;
    before.rect.height = heightBefore;
    return to != before ? std::make_unique<sticky::NoteUndoAction>(page, &card, before, to, "Markdown") : nullptr;
}

}  // namespace xqt::collected
