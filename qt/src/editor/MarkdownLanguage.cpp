#include "MarkdownLanguage.h"

#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>

#include "markdown/MdFormat.h"
#include "markdown/MdRaw.h"

#include "SourceCode.h"
#include "SourceHighlighter.h"

namespace xqt {

namespace {
class MarkdownHighlighter final: public SourceHighlighter {
public:
    explicit MarkdownHighlighter(QTextDocument* document): SourceHighlighter(document) { colourWhole(); }

protected:
    std::vector<source::Span> spansOf(const QString& text) const override {
        const std::string marker = std::string(md::raw::MARKER) + "\n";
        std::vector<source::Span> spans;
        source::addSpans(spans, md::raw::drawn(marker + text.toStdString()).colours, marker.size(), text);
        return spans;
    }
};

size_t bytesTo(const QString& text, int position) {
    return static_cast<size_t>(QStringView(text).left(position).toUtf8().size());
}
int placeOf(const std::string& utf8, size_t byte) {
    return static_cast<int>(QString::fromUtf8(utf8.data(), static_cast<qsizetype>(byte)).size());
}
}  // namespace

const QRegularExpression& MarkdownLanguage::items() const {
    static const QRegularExpression items(
            QStringLiteral("^(\\s*)((?:[-*+]|\\d{1,9}[.)])(?: +\\[[ xX]\\](?= ))?|>) +"));
    return items;
}

source::Pairs MarkdownLanguage::pairs() const {
    return {QStringLiteral("([{"), QStringLiteral(")]}"), QStringLiteral("\"$`"), QStringLiteral("*_~")};
}

QString MarkdownLanguage::link(const QString& address, const QString& text) const {
    return QStringLiteral("[%1](%2)").arg(text, address);
}

std::optional<source::Selection> MarkdownLanguage::run(const QString& command, QTextDocument& document,
                                                       source::Selection s) const {
    if (command == QLatin1String("newLine")) {
        const int lines = document.blockCount();
        const auto now = SourceLanguage::run(command, document, s);
        const QTextBlock line = now ? document.findBlock(now->caret) : QTextBlock();
        if (s.anchor == s.caret && document.blockCount() == lines && line.isValid() && line.text().isEmpty() &&
            !line.previous().text().trimmed().isEmpty()) {
            // The list ended: an empty line, or what is written next would still be of its last item
            QTextCursor c(line);
            c.joinPreviousEditBlock();
            c.insertText(QStringLiteral("\n"));
            c.endEditBlock();
            return source::Selection{c.position(), c.position()};
        }
        return now;
    }
    static const std::map<QString, std::string> own{{QStringLiteral("strong"), "bold"},
                                                    {QStringLiteral("emphasis"), "italic"},
                                                    {QStringLiteral("raw"), "code"},
                                                    {QStringLiteral("formula"), "inlineMath"}};
    const auto known = own.find(command);
    const auto action = md::format::actionNamed(known == own.end() ? command.toStdString() : known->second);
    if (!action) {
        return SourceLanguage::run(command, document, s);
    }
    const QString text = source::textOf(document);
    const std::string utf8 = text.toStdString();
    const md::format::Edit e = md::format::apply(utf8, bytesTo(text, s.anchor), bytesTo(text, s.caret), *action);
    QTextCursor c(&document);
    c.setPosition(placeOf(utf8, e.from));
    c.setPosition(placeOf(utf8, e.to), QTextCursor::KeepAnchor);
    c.insertText(QString::fromStdString(e.with));
    const std::string after = source::textOf(document).toStdString();
    return source::Selection{placeOf(after, e.anchor), placeOf(after, e.caret)};
}

std::vector<source::CodeBlock> MarkdownLanguage::codeBlocks(const QString& text) const {
    return source::codeBlocks(text, false);
}

std::vector<source::Landmark> MarkdownLanguage::outline(const QString& text) const {
    static const QRegularExpression heading(QStringLiteral("^ {0,3}(#{1,6})[ \\t]+(.*?)(?:[ \\t]+#+)?[ \\t]*$"));
    static const QRegularExpression under(QStringLiteral("^ {0,3}(=+|-+)[ \\t]*$"));
    static const QRegularExpression label(QStringLiteral("\\s*\\{#[^}]*\\}$"));
    // (words above a line of === or ---; not a list, a quote or a table)
    static const QRegularExpression words(QStringLiteral("^ {0,3}(?![-+*>|#=`~]|\\d+[.)]\\s)\\S"));
    std::vector<source::Landmark> found;
    QString before;
    int beforeAt = -1;
    bool front = false;  // in the lines between the --- a text begins with
    source::eachLineOutside(text, codeBlocks(text), [&](const QString& line, int at) {
        if (at == 0 && line.trimmed() == QLatin1String("---")) {
            front = text.indexOf(QLatin1String("\n---"), 3) > 0;
            return;
        }
        if (front) {
            front = line.trimmed() != QLatin1String("---");
            return;
        }
        if (const auto m = heading.match(line); m.hasMatch()) {
            found.push_back({m.captured(2).remove(label), static_cast<int>(m.capturedLength(1)), at});
        } else if (const auto u = under.match(line); u.hasMatch() && beforeAt >= 0) {
            found.push_back({before.trimmed().remove(label), u.captured(1).startsWith(u'=') ? 1 : 2, beforeAt});
        }
        const bool may = words.match(line).hasMatch();
        before = may ? line : QString();
        beforeAt = may ? at : -1;
    });
    return found;
}

SourceHighlighter* MarkdownLanguage::highlight(QTextDocument* document) const {
    return new MarkdownHighlighter(document);
}

}  // namespace xqt
