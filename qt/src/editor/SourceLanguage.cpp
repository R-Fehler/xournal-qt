#include "SourceLanguage.h"

#include "SourceHighlighter.h"

namespace xqt {

QString SourceLanguage::name() const { return QStringLiteral("plain"); }

QString SourceLanguage::commentMark() const { return {}; }

std::optional<source::Selection> SourceLanguage::run(const QString& command, QTextDocument& document,
                                                     source::Selection selection) const {
    if (command == QLatin1String("indent")) {
        return source::indent(document, selection, step);
    }
    if (command == QLatin1String("unindent")) {
        return source::unindent(document, selection, step);
    }
    if (command == QLatin1String("newLine")) {
        return source::newLine(document, selection, step);
    }
    if (command == QLatin1String("comment") && !commentMark().isEmpty()) {
        return source::toggleComment(document, selection, commentMark());
    }
    if (command == QLatin1String("moveLineUp") || command == QLatin1String("moveLineDown")) {
        return source::moveLines(document, selection, command.endsWith(QLatin1String("Down")));
    }
    if (command == QLatin1String("copyLineUp") || command == QLatin1String("copyLineDown")) {
        return source::copyLines(document, selection, command.endsWith(QLatin1String("Down")));
    }
    if (command == QLatin1String("deleteLine")) {
        return source::deleteLines(document, selection);
    }
    if (command == QLatin1String("selectLine")) {
        return source::wholeLines(document, selection);
    }
    if (command == QLatin1String("lineBelow") || command == QLatin1String("lineAbove")) {
        return source::openLine(document, selection, command == QLatin1String("lineBelow"));
    }
    return std::nullopt;
}

SourceHighlighter* SourceLanguage::highlight(QTextDocument* document) const { return new SourceHighlighter(document); }

}  // namespace xqt
