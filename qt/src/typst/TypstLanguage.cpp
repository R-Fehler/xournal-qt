#include "TypstLanguage.h"

#include <QHash>
#include <QTextCursor>
#include <algorithm>

#include "editor/SourceCode.h"

#include "TypstHighlighter.h"

namespace xqt::typst {

QString TypstLanguage::name() const { return QStringLiteral("typst"); }

QString TypstLanguage::commentMark() const { return QStringLiteral("//"); }

const QRegularExpression& TypstLanguage::items() const {
    static const QRegularExpression items(QStringLiteral("^(\\s*)([-+/]|\\d{1,9}\\.) +"));
    return items;
}

source::Pairs TypstLanguage::pairs() const {
    return {QStringLiteral("([{"), QStringLiteral(")]}"), QStringLiteral("\"$`"), QStringLiteral("*_")};
}

QString TypstLanguage::link(const QString& address, const QString& text) const {
    return QStringLiteral("#link(\"%1\")[%2]").arg(address, text);
}

std::optional<source::Selection> TypstLanguage::run(const QString& command, QTextDocument& d,
                                                    source::Selection s) const {
    static const QHash<QString, QString> signs = {{QStringLiteral("strong"), QStringLiteral("*")},
                                                  {QStringLiteral("emphasis"), QStringLiteral("_")},
                                                  {QStringLiteral("raw"), QStringLiteral("`")},
                                                  {QStringLiteral("formula"), QStringLiteral("$")}};
    if (const auto sign = signs.constFind(command); sign != signs.constEnd()) {
        return source::surround(d, s, *sign);
    }
    if (command == QLatin1String("heading")) {
        return source::heading(d, s, u'=');
    }
    if (command == QLatin1String("paragraph")) {
        return source::headingOf(d, s, u'=', 0);
    }
    for (int level = 1; level <= 3; ++level) {
        if (command == QStringLiteral("heading%1").arg(level)) {
            return source::headingOf(d, s, u'=', level);
        }
    }
    if (command == QLatin1String("bulletList")) {
        return source::toggleList(d, s, QStringLiteral("- "));
    }
    if (command == QLatin1String("numberedList")) {
        return source::toggleList(d, s, QStringLiteral("+ "));
    }
    const int from = std::min(s.anchor, s.caret), to = std::max(s.anchor, s.caret);
    if (command == QLatin1String("table")) {
        return source::insertSnippet(
                d, to, to,
                source::onOwnLine(d, to,
                                  QStringLiteral("#table(\n  columns: 2,\n  [${Header}], [Header],\n  [Cell], [Cell],\n)\n")));
    }
    if (command == QLatin1String("link")) {
        QTextCursor c(&d);
        c.setPosition(from);
        c.setPosition(to, QTextCursor::KeepAnchor);
        return source::insertSnippet(d, from, to, link(QStringLiteral("${https://}"), c.selectedText()));
    }
    if (command == QLatin1String("reference")) {
        return source::insertSnippet(d, from, to, QStringLiteral("@"));
    }
    return SourceLanguage::run(command, d, s);
}

std::vector<source::CodeBlock> TypstLanguage::codeBlocks(const QString& text) const {
    return source::codeBlocks(text, true);
}

std::vector<source::Landmark> TypstLanguage::outline(const QString& text) const {
    static const QRegularExpression heading(QStringLiteral("^\\s*(=+)\\s+(.+)$"));
    static const QRegularExpression label(QStringLiteral("<([A-Za-z_][\\w.:-]*)>"));
    static const QRegularExpression comment(QStringLiteral("(^|\\s)//.*$"));
    std::vector<source::Landmark> found;
    source::eachLineOutside(text, codeBlocks(text), [&](QString line, int at) {
        line.remove(comment);
        if (const auto m = heading.match(line); m.hasMatch()) {
            found.push_back({m.captured(2).remove(label).trimmed(), static_cast<int>(m.capturedLength(1)), at});
        }
        for (auto it = label.globalMatch(line); it.hasNext();) {
            const auto m = it.next();
            found.push_back({m.captured(1), 0, at + static_cast<int>(m.capturedStart())});
        }
    });
    return found;
}

SourceHighlighter* TypstLanguage::highlight(QTextDocument* document) const { return new TypstHighlighter(document); }

}  // namespace xqt::typst
