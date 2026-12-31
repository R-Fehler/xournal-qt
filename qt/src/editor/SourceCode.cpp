#include "SourceCode.h"

#include <QHash>
#include <QSet>

#include "markdown/MdHighlight.h"

#include "SourceHighlighter.h"

namespace xqt {

namespace {
/// How a line is a comment: before it, and after it
const QPair<QString, QString>& commentOf(const QString& language) {
    static const QHash<QString, QPair<QString, QString>> known = [] {
        QHash<QString, QPair<QString, QString>> all;
        const auto add = [&](const char* mark, const char* end, const char* languages) {
            for (const QString& name: QString::fromLatin1(languages).split(u' ')) {
                all.insert(name, {QString::fromLatin1(mark), QString::fromLatin1(end)});
            }
        };
        add("#", "", "python py sh bash zsh shell console fish yaml yml toml r julia jl ruby rb perl pl make makefile "
                     "calc cmake dockerfile gnuplot nix elixir ex tcl awk conf ps1 powershell");
        add("--", "", "sql lua haskell hs ada vhdl elm");
        add("%", "", "tex latex bib bibtex matlab octave m erlang erl prolog");
        add(";", "", "lisp clojure clj scheme ini asm");
        add("!", "", "fortran f90 f95");
        add("<!--", "-->", "html htm xml svg md markdown vue qrc ui");
        add("/*", "*/", "css");
        add("(*", "*)", "ocaml ml pascal");
        add("", "", "json csv txt text diff patch log");
        return all;
    }();
    static const QPair<QString, QString> slashes{QStringLiteral("//"), QString()};
    const auto it = known.constFind(language.toLower());
    return it == known.constEnd() ? slashes : *it;
}

class CodeHighlighter final: public SourceHighlighter {
public:
    CodeHighlighter(QTextDocument* document, QString language):
            SourceHighlighter(document), language(std::move(language)) {
        colourWhole();
    }

protected:
    std::vector<source::Span> spansOf(const QString& text) const override {
        std::vector<source::Span> spans;
        source::addColours(spans, text, language, 0);
        return spans;
    }

private:
    QString language;
};
}  // namespace

void source::eachLineOutside(const QString& text, const std::vector<CodeBlock>& blocks,
                             const std::function<void(const QString& line, int position)>& line) {
    auto block = blocks.begin();
    for (qsizetype at = 0; at <= text.size();) {
        qsizetype end = text.indexOf(u'\n', at);
        end = end < 0 ? text.size() : end;
        while (block != blocks.end() && block->end < at) {
            ++block;
        }
        if (block == blocks.end() || at < block->start) {
            line(text.mid(at, end - at), static_cast<int>(at));
        }
        at = end + 1;
    }
}

CodeLanguage::CodeLanguage(QString language, bool whole): language(std::move(language)), whole(whole) {}

QString CodeLanguage::commentMark() const { return commentOf(language).first; }
QString CodeLanguage::commentEnd() const { return commentOf(language).second; }

QString CodeLanguage::deeperAfter() const {
    static const QSet<QString> colon{QStringLiteral("python"), QStringLiteral("py"), QStringLiteral("yaml"),
                                     QStringLiteral("yml"), QStringLiteral("nim")};
    return SourceLanguage::deeperAfter() + (colon.contains(language.toLower()) ? QStringLiteral(":") : QString());
}

const QRegularExpression& CodeLanguage::items() const {
    static const QRegularExpression none;
    return none;
}

source::Pairs CodeLanguage::pairs() const {
    return {QStringLiteral("([{"), QStringLiteral(")]}"), QStringLiteral("\"'`"), {}};
}

SourceHighlighter* CodeLanguage::highlight(QTextDocument* document) const {
    return whole ? new CodeHighlighter(document, language) : SourceLanguage::highlight(document);
}

namespace source {

std::vector<CodeBlock> codeBlocks(const QString& text, bool inLine) {
    static const QRegularExpression ownLine(QStringLiteral("^ *(`{3,}|~{3,}) *([^\\s`{,]*)[^`]*$"));
    static const QRegularExpression anywhere(QStringLiteral("(?<!`)(`{3,})([A-Za-z0-9_+#.-]*)\\s*$"));
    std::vector<CodeBlock> blocks;
    QString fence;
    qsizetype at = 0;
    while (at <= text.size()) {
        qsizetype end = text.indexOf(u'\n', at);
        if (end < 0) {
            end = text.size();
        }
        const QStringView line = QStringView(text).mid(at, end - at);
        if (fence.isEmpty()) {
            if (line.contains(u"```") || (!inLine && line.contains(u"~~~"))) {
                const QRegularExpressionMatch m = (inLine ? anywhere : ownLine).matchView(line);
                if (m.hasMatch()) {
                    fence = m.captured(1);
                    const int start = static_cast<int>(std::min(end + 1, text.size()));
                    blocks.push_back({m.captured(2), start, static_cast<int>(text.size())});
                }
            }
        } else if (inLine ? line.contains(fence) :
                            line.trimmed().startsWith(fence) &&
                                    line.trimmed().count(fence.front()) == line.trimmed().size()) {
            blocks.back().end = std::max(blocks.back().start, static_cast<int>(at) - 1);
            fence.clear();
        }
        at = end + 1;
    }
    return blocks;
}

bool coloursAvailable() { return md::highlightingAvailable(); }

void addSpans(std::vector<Span>& spans, const std::vector<md::CodeSpan>& colours, size_t begin, const QString& text,
              int at) {
    const std::string utf8 = text.toStdString();
    // From bytes to places of the QString, going on from the last one
    size_t byte = 0;
    int place = 0;
    const auto placeOf = [&](size_t wanted) {
        for (; byte < wanted && byte < utf8.size(); ++byte) {
            const auto c = static_cast<unsigned char>(utf8[byte]);
            place += (c & 0xc0) == 0x80 ? 0 : c >= 0xf0 ? 2 : 1;
        }
        return place;
    };
    for (const md::CodeSpan& s: colours) {
        const auto from = static_cast<size_t>(s.start);
        if (from < begin + byte) {
            continue;  // (they come in order; before the text)
        }
        QTextCharFormat f;
        f.setForeground(QColor(s.color.red, s.color.green, s.color.blue));
        if (s.bold) {
            f.setFontWeight(QFont::Bold);
        }
        if (s.italic) {
            f.setFontItalic(true);
        }
        const int start = placeOf(from - begin);
        spans.push_back({at + start, placeOf(from - begin + static_cast<size_t>(s.length)) - start, f});
    }
}

void addColours(std::vector<Span>& spans, const QString& code, const QString& language, int at) {
    if (!language.isEmpty() && !code.isEmpty() && md::highlightingAvailable()) {
        addSpans(spans, md::highlight(code.toStdString(), language.toStdString()), 0, code, at);
    }
}

}  // namespace source

}  // namespace xqt
