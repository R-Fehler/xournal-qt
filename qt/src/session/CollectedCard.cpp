#include "CollectedCard.h"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <shared_mutex>

#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUrl>

#include "model/Document.h"
#include "model/Element.h"
#include "model/Font.h"
#include "model/Image.h"
#include "model/Layer.h"
#include "model/Stroke.h"
#include "model/Text.h"
#include "model/XojPage.h"

#include "DocumentSession.h"
#include "InlineMarkdown.h"
#include "MarkdownLinks.h"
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

std::unique_ptr<Text> textFor(const Quote& quote, double wrap) {
    auto text = std::make_unique<Text>();
    text->setFont(XojFont(quote.family, quote.size));
    text->setText(quote.markdown);
    text->setWrap(wrap);
    return text;
}

Quote footerFor(const Quote& quote, const Source& source) { return {footerText(source), quote.family, FOOTER_SIZE}; }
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

Element* pictureOf(const Layer& layer) {
    for (const Element* e: layer.getElementsView()) {
        if (e->getType() != ELEMENT_IMAGE) {
            continue;
        }
        if (const auto mark = markOf(e->getData()); mark && mark->value("picture").toBool()) {
            return const_cast<Element*>(e);
        }
    }
    return nullptr;
}

std::string plainAsMarkdown(const QString& text) {
    // The lines of a PDF flow together; a word broken over two of them is one word
    QString plain = text;
    static const QRegularExpression broken(QStringLiteral("(\\p{L})[-\u00ad\u2010]\\s*\\n\\s*(?=\\p{Ll})"));
    plain.replace(broken, QStringLiteral("\\1"));
    plain = plain.simplified();
    QString out;
    for (qsizetype i = 0; i < plain.size(); ++i) {
        const QChar c = plain[i];
        // (an underscore within a word means nothing)
        const bool inWord = i > 0 && i + 1 < plain.size() && plain[i - 1].isLetterOrNumber() &&
                            plain[i + 1].isLetterOrNumber();
        if (QStringLiteral("\\`*[]<>$|~").contains(c) || (c == u'_' && !inWord) ||
            (i == 0 && QStringLiteral("#-+=").contains(c)) ||
            (c == u'&' && i + 1 < plain.size() && (plain[i + 1].isLetter() || plain[i + 1] == u'#'))) {
            out += u'\\';
        } else if ((c == u'.' || c == u')') && i > 0 &&
                   std::all_of(plain.cbegin(), plain.cbegin() + i, [](QChar d) { return d.isDigit(); })) {
            out += u'\\';  // ("1. " would begin a list)
        }
        out += c;
    }
    return out.toStdString();
}

double quoteRoom(const Quote& quote, const Source& source, double width, double height) {
    const double wrap = textWidth(width);
    return height - 2 * sticky::TEXT_PADDING - FOOTER_GAP - heightAt(*textFor(footerFor(quote, source), wrap), wrap) - 1;
}

std::vector<std::string> parts(const Quote& quote, double width, double room) {
    const double wrap = textWidth(width);
    std::vector<std::string> out;
    const auto fits = [&](const std::string& s) {
        return heightAt(*textFor({s, quote.family, quote.size}, wrap), wrap) <= room;
    };
    std::string rest = quote.markdown;
    while (!rest.empty() && !fits(rest)) {
        // The most words that fit
        std::vector<size_t> ends;
        for (size_t i = 1; i < rest.size(); ++i) {
            if ((rest[i] == ' ' || rest[i] == '\n') && rest[i - 1] != ' ' && rest[i - 1] != '\n') {
                ends.push_back(i);
            }
        }
        size_t low = 0, high = ends.size();  // (ends[low - 1] fits, ends[high] does not)
        while (low < high) {
            const size_t mid = (low + high) / 2;
            if (fits(rest.substr(0, ends[mid]))) {
                low = mid + 1;
            } else {
                high = mid;
            }
        }
        if (ends.empty() || low == 0) {
            break;  // (one word higher than a page: as it is)
        }
        out.push_back(rest.substr(0, ends[low - 1]));
        const size_t next = rest.find_first_not_of(" \n", ends[low - 1]);
        rest = next == std::string::npos ? std::string() : rest.substr(next);
    }
    if (!rest.empty()) {
        out.push_back(rest);
    }
    return out;
}

std::string markdownOf(const Layer& card, const std::string& picture) {
    std::string out;
    const auto add = [&](const std::string& part) {
        if (!part.empty()) {
            out += (out.empty() ? "" : "\n\n") + part;
        }
    };
    if (const Text* quote = sticky::textOf(card)) {
        add(quote->getText());
    }
    add(picture);
    if (const Text* footer = footerOf(card)) {
        add(footer->getText());
    }
    return out;
}

std::string markdownForApps(const Layer& card) {
    std::string text = markdownOf(card);
    const Text* footer = footerOf(card);
    if (!footer) {
        return text;
    }
    std::vector<links::Change> changes;
    for (const md::LinkHit& hit: md::linkBoxes(*footer)) {
        const QString target = QString::fromStdString(hit.target);
        const auto link = links::parse(target);
        if (link && fs::path(link->path.toStdString()).is_absolute()) {
            const qsizetype place = target.indexOf(QLatin1Char('#'));
            changes.push_back({target, QUrl::fromLocalFile(link->path).toString(QUrl::FullyEncoded) +
                                               (place >= 0 ? target.mid(place) : QString()),
                               false});
        }
    }
    links::rewriteMarkdown(text, changes);
    return text;
}

std::string footerText(const Source& source) {
    // (a long title is cut: the heading has all of it)
    const QString title = source.title.size() > FOOTER_TITLE_CHARS
                                  ? source.title.left(FOOTER_TITLE_CHARS - 1).trimmed() + QChar(0x2026)
                                  : source.title;
    QStringList parts{title, source.place};
    parts.removeAll(QString());
    const QString said = escaped(parts.join(QStringLiteral(" \u00b7 ")), !source.link);
    return (source.link ? QStringLiteral("[") + said + QStringLiteral("](") + links::write(*source.link) + QLatin1Char(')')
                        : said)
            .toStdString();
}

double textWidth(double cardWidth) {
    return std::max(sticky::MIN_TEXT_WIDTH, cardWidth * TEXT_SHARE - sticky::TEXT_PADDING);
}

Layer* make(double x, double y, double width, const Quote& quote, const Source& source, Color bar,
            const std::optional<Picture>& picture, double maxHeight) {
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
    if (picture && picture->width > 0 && picture->height > 0) {
        auto image = std::make_unique<Image>();
        image->setImage(std::string(picture->png));
        const auto natural = image->getNaturalSize();
        double scale = std::min(1.0, wrap / picture->width);
        if (maxHeight > 0) {
            double others = 2 * sticky::TEXT_PADDING + FOOTER_GAP +
                            heightAt(*textFor(footerFor(quote, source), wrap), wrap) + 1;
            if (!quote.markdown.empty()) {
                others += heightAt(*textFor(quote, wrap), wrap) + PICTURE_GAP;
            }
            scale = std::min(scale, std::max(20.0, maxHeight - others) / picture->height);
        }
        if (natural.width > 0 && natural.height > 0) {
            image->setTransformation({picture->width * scale / natural.width, 0, 0,
                                      picture->height * scale / natural.height, {origin.x, origin.y}});
            image->setData(withMark({}, {{"picture", true}}));
            layer->addElement(std::move(image));
        }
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
    const Element* picture = pictureOf(card);
    const Text* footer = nullptr;
    double bottom = sticky::TEXT_PADDING;  // (from the card's top)
    for (const Element* e: card.getElementsView()) {
        if (isFooter(*e)) {
            footer = static_cast<const Text*>(e);
        } else if (e == quote) {
            bottom = std::max(bottom, sticky::TEXT_PADDING + heightAt(*quote, wrap));
        } else if (e == picture) {
            continue;  // (below the quote, wherever it is now)
        } else if (e->getType() != ELEMENT_STROKE) {
            const auto box = e->getBoundingBox();
            bottom = std::max(bottom, box.y + box.height - look->rect.y);
        }
    }
    if (picture) {
        bottom += (bottom > sticky::TEXT_PADDING ? PICTURE_GAP : 0) + picture->getBoundingBox().height;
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
    if (Element* picture = pictureOf(card)) {
        // (right above the footer: where it is depends on the paper alone, so undoing a change of the quote's text
        // and then of the size puts it back)
        const auto box = picture->getBoundingBox();
        picture->move(paper.x + sticky::TEXT_PADDING - box.x,
                      std::max(paper.y + sticky::TEXT_PADDING, y - FOOTER_GAP - box.height) - box.y);
    }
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
        const Element* picture = pictureOf(card);
        const double below = (picture ? PICTURE_GAP + picture->getBoundingBox().height : 0) +
                             (footer ? FOOTER_GAP + heightAt(*footer, textWidth(to.rect.width)) : 0) +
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
