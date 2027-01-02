#include "MarkdownSource.h"

#include "CellSuggestions.h"

#include "editor/MarkdownLanguage.h"

#include "EmojiData.h"
#include "MdReferences.h"

namespace xqt {

namespace {
constexpr size_t MOST = 8;
}

MarkdownSource::MarkdownSource(QObject* parent): SourceDocument(std::make_unique<MarkdownLanguage>(), parent) {}

MarkdownSource::MarkdownSource(DocumentSession& session, QObject* parent):
        SourceDocument(session, std::make_unique<MarkdownLanguage>(), parent) {}

void MarkdownSource::suggest(int position, bool asked) {
    if (const auto found = cellsuggest::at(text.toStdString(), static_cast<size_t>(text.left(position).toUtf8().size()), composed, asked)) {
        QVariantList items;
        for (const auto& i: found->items) {
            // (`quiet`: none is chosen by itself, so that Enter stays a new line)
            items.append(QVariantMap{{"label", i.label}, {"apply", i.apply}, {"detail", i.detail}, {"args", i.args}, {"kind", i.kind}, {"fits", true}, {"quiet", true}});
        }
        Q_EMIT suggested(position, position + static_cast<int>(composed.size() - found->word.size()), items);
        return;
    }
    // What is on the line before the cursor, with what the on-screen keyboard is still writing
    const qsizetype line = position > 0 ? text.lastIndexOf(u'\n', position - 1) + 1 : 0;
    const std::string before = (text.mid(line, position - line) + composed).toStdString();
    const auto fromOf = [&](std::string_view typed, int signs) {
        const auto length = QString::fromUtf8(typed.data(), static_cast<qsizetype>(typed.size())).size();
        return position + static_cast<int>(composed.size() - length) - signs;
    };
    QVariantList items;
    linkAt = -1;
    if (links && before.find("[[") != std::string::npos) {
        if (const auto typed = md::obsidian::typedLink((text.left(position) + composed).toStdString())) {
            for (const LinkSuggestion& s: links(*typed)) {
                items.append(QVariantMap{{"label", QString::fromStdString(s.name)},
                                         {"apply", QString::fromStdString(s.text)},
                                         {"detail", QString::fromStdString(s.detail)},
                                         {"kind", "link"},
                                         {"fits", true}});
            }
            linkAt = fromOf(typed->text, 2);
            Q_EMIT suggested(position, linkAt, items);
            return;
        }
    }
    if (const std::string_view name = emoji::typedShortcode(before); !name.empty()) {
        for (const auto& c: emoji::complete(std::string(name), MOST)) {
            items.append(QVariantMap{
                    {"label", u':' + QString::fromUtf8(c.name.data(), static_cast<qsizetype>(c.name.size())) + u':'},
                    {"apply", QString::fromUtf8(c.emoji->emoji)},
                    {"detail", QString()},
                    {"kind", "emoji"},
                    {"fits", true}});
        }
        Q_EMIT suggested(position, fromOf(name, 1), items);
        return;
    }
    if (const std::string_view typed = md::refs::typedReference(before); !typed.empty()) {
        for (const auto& s: md::refs::complete(text.toStdString(), std::string(typed), MOST)) {
            const QString shown = QString::fromStdString(s.shown), caption = QString::fromStdString(s.text);
            items.append(QVariantMap{{"label", QString::fromStdString("@" + s.id)},
                                     {"apply", QString::fromStdString("@" + s.id)},
                                     {"detail", caption.isEmpty() ? shown : shown + QStringLiteral(": ") + caption},
                                     {"kind", "label"},
                                     {"fits", true}});
        }
        Q_EMIT suggested(position, fromOf(typed, 0), items);
        return;
    }
    Q_EMIT suggested(position, position, items);
}

QVariantMap MarkdownSource::applySuggestion(int from, int to, const QString& apply) {
    if (from == linkAt && from >= 0) {  // (with the "]]" that came with the "[[")
        to += QStringView(text).mid(to).startsWith(u"]]") ? 2 : 0;
    }
    return SourceDocument::applySuggestion(from, to, apply);
}

QVariantMap MarkdownSource::signatureAt(int position) const {
    return cellsuggest::signatureMap(text.toStdString(), static_cast<size_t>(text.left(position).toUtf8().size()), composed);
}

}  // namespace xqt
