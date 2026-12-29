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
    return std::nullopt;
}

SourceHighlighter* SourceLanguage::highlight(QTextDocument* document) const { return new SourceHighlighter(document); }

}  // namespace xqt
