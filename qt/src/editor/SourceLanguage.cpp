#include "SourceLanguage.h"

#include <QTextDocument>
#include <algorithm>

#include "SourceCode.h"
#include "SourceHighlighter.h"

namespace xqt {

SourceLanguage::SourceLanguage() = default;
SourceLanguage::~SourceLanguage() = default;

std::vector<source::CodeBlock> SourceLanguage::codeBlocks(const QString&) const { return {}; }

const SourceLanguage& SourceLanguage::at(const QTextDocument& document, int position) const {
    if (const std::pair now{&document, document.revision()}; known != now) {
        known = now;
        blocks = codeBlocks(source::textOf(document));
    }
    const auto it = std::find_if(blocks.begin(), blocks.end(), [&](const source::CodeBlock& b) {
        return position >= b.start && position <= b.end;
    });
    if (it == blocks.end()) {
        return *this;
    }
    auto& language = inner[it->language];
    if (!language) {
        language = std::make_unique<CodeLanguage>(it->language);
    }
    language->setIndent(step);
    return *language;
}

QString SourceLanguage::name() const { return QStringLiteral("plain"); }

QString SourceLanguage::commentMark() const { return {}; }

const QRegularExpression& SourceLanguage::items() const { return source::plainItems(); }

source::Pairs SourceLanguage::pairs() const { return {QStringLiteral("([{"), QStringLiteral(")]}"), QStringLiteral("\""), {}}; }

QString SourceLanguage::link(const QString&, const QString&) const { return {}; }

std::optional<source::Selection> SourceLanguage::typed(QChar sign, QTextDocument& document,
                                                       source::Selection selection) const {
    return sign == u'\b' ? source::erasePair(document, selection, pairs()) :
                           source::typePaired(document, selection, sign, pairs());
}

std::optional<source::Selection> SourceLanguage::run(const QString& command, QTextDocument& document,
                                                     source::Selection selection) const {
    if (command == QLatin1String("indent")) {
        if (const auto nested = source::nestItems(document, selection, true, step, items())) {
            return nested;
        }
        return source::indent(document, selection, step);
    }
    if (command == QLatin1String("unindent")) {
        if (const auto out = source::nestItems(document, selection, false, step, items())) {
            return out;
        }
        return source::unindent(document, selection, step);
    }
    if (command == QLatin1String("newLine")) {
        return source::newLine(document, selection, step, items(), deeperAfter());
    }
    if (command == QLatin1String("plainLine")) {
        return source::newLine(document, selection, step, QRegularExpression(), {});
    }
    if (command == QLatin1String("comment") && !commentMark().isEmpty()) {
        return source::toggleComment(document, selection, commentMark(), commentEnd());
    }
    if (command == QLatin1String("moveLineUp") || command == QLatin1String("moveLineDown")) {
        return source::moveItems(document, selection, command.endsWith(QLatin1String("Down")), items());
    }
    if (command == QLatin1String("copyLineUp") || command == QLatin1String("copyLineDown")) {
        return source::copyLines(document, selection, command.endsWith(QLatin1String("Down")));
    }
    if (command == QLatin1String("deleteLine")) {
        return source::deleteItems(document, selection, items());
    }
    if (command == QLatin1String("selectLine")) {
        return source::wholeLines(document, selection);
    }
    if (command == QLatin1String("lineBelow") || command == QLatin1String("lineAbove")) {
        return source::openLine(document, selection, command == QLatin1String("lineBelow"));
    }
    return std::nullopt;
}

std::vector<source::Landmark> SourceLanguage::outline(const QString&) const { return {}; }

SourceHighlighter* SourceLanguage::highlight(QTextDocument* document) const { return new SourceHighlighter(document); }

}  // namespace xqt
