// The source editor's parts without the compiler: the colours (TypstTokens.h, TypstHighlighter.h) and Typst's commands
// (TypstLanguage.h).
#include <QStringList>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>

#include <gtest/gtest.h>

#include "typst/TypstHighlighter.h"
#include "typst/TypstLanguage.h"
#include "typst/TypstTokens.h"

using namespace xqt::typst;

namespace {
/// The topmost kind at each occurrence of `word` in a text of several lines ("-": none).
QString kindAt(const QString& text, const QString& word) {
    OpenModes open;
    static const char* names[] = {"heading", "strong",  "emphasis", "listmark", "raw",    "label",   "link", "escape",
                                  "formula", "keyword", "function", "string",   "number", "comment", "mark"};
    for (const QString& line: text.split(u'\n')) {
        const std::vector<Token> tokens = tokenize(line, open);
        if (const qsizetype at = line.indexOf(word); at >= 0) {
            QString kind = "-";
            for (const Token& t: tokens) {
                if (t.start <= at && at < t.start + t.length) {
                    kind = names[static_cast<int>(t.kind)];
                }
            }
            return kind;
        }
    }
    return "not there";
}
}  // namespace

TEST(TypstTokens, textAndItsMarks) {
    EXPECT_EQ(kindAt("= A heading", "heading"), "heading");
    EXPECT_EQ(kindAt("plain words", "words"), "-");
    EXPECT_EQ(kindAt("some *strong* word", "strong"), "strong");
    EXPECT_EQ(kindAt("some _soft_ word", "soft"), "emphasis");
    EXPECT_EQ(kindAt("- an item", "- "), "listmark");
    EXPECT_EQ(kindAt("see @fig-one there", "fig-one"), "label");
    EXPECT_EQ(kindAt("= Title <intro>", "intro"), "label");
    EXPECT_EQ(kindAt("https://example.org/x and", "example"), "link");
    EXPECT_EQ(kindAt("a `code` b", "code"), "raw");
    EXPECT_EQ(kindAt("a // remark", "remark"), "comment");
}

TEST(TypstTokens, codeAndFormulas) {
    EXPECT_EQ(kindAt("#let x = 12", "let"), "keyword");
    EXPECT_EQ(kindAt("#let x = 12", "12"), "number");
    EXPECT_EQ(kindAt("#image(\"a.png\")", "image"), "function");
    EXPECT_EQ(kindAt("#image(\"a.png\")", "a.png"), "string");
    EXPECT_EQ(kindAt("the $x^2$ formula", "x^2"), "formula");
    EXPECT_EQ(kindAt("the $x^2$ formula", "formula"), "-");
    EXPECT_EQ(kindAt("#strong[words] after", "after"), "-");
}

TEST(TypstTokens, whatLastsOverLines) {
    EXPECT_EQ(kindAt("/* one\ntwo */ three", "two"), "comment");
    EXPECT_EQ(kindAt("/* one\ntwo */ three", "three"), "-");
    EXPECT_EQ(kindAt("```\nraw line\n```\nafter", "raw line"), "raw");
    EXPECT_EQ(kindAt("```\nraw line\n```\nafter", "after"), "-");
    EXPECT_EQ(kindAt("$ a \\\n + b $\nafter", "+ b"), "formula");
    EXPECT_EQ(kindAt("$ a \\\n beta $\nafter", "beta"), "function");  // (a name in a formula)
    EXPECT_EQ(kindAt("$ a \\\n beta $\nafter", "after"), "-");
    EXPECT_EQ(kindAt("#table(\n  columns: 2,\n)\nafter", "2"), "number");
    EXPECT_EQ(kindAt("#table(\n  columns: 2,\n)\nafter", "after"), "-");
}

TEST(TypstTokens, aFunctionWithContentInsideCodeEndsWhereItEnds) {
    // (the end of a show rule's content block inside a function's body inside a call's arguments)
    const QString text = "#show: style.with(\n"
                         "    breakable: false,\n"
                         "    caption-style: it => {\n"
                         "        // Bold the caption\n"
                         "        show figure.caption: cap => [\n"
                         "            #strong[#cap.supplement #cap.counter.display(cap.numbering):] #cap.body\n"
                         "        ]\n"
                         "        it\n"
                         "    },\n"
                         ")\n"
                         "\n"
                         "#show: thesis.with(\n"
                         "    author: \"Nick\",\n"
                         ")\n"
                         "= A heading\n";
    EXPECT_EQ(kindAt(text, "false"), "keyword");
    EXPECT_EQ(kindAt(text, "Bold"), "comment");
    EXPECT_EQ(kindAt(text, "strong["), "function");
    EXPECT_EQ(kindAt(text, "Nick"), "string");
    EXPECT_EQ(kindAt(text, "A heading"), "heading");
}

TEST(TypstLanguage, itsCommandsChangeTheText) {
    const TypstLanguage typst;
    QTextDocument doc;
    const auto after = [&](const char* command, const char* text) {
        doc.setPlainText(text);
        const int end = doc.characterCount() - 1;
        return typst.run(command, doc, {0, end}) ? doc.toPlainText() : QStringLiteral("(not known)");
    };
    EXPECT_EQ(after("strong", "word"), "*word*");
    EXPECT_EQ(after("emphasis", "word"), "_word_");
    EXPECT_EQ(after("raw", "word"), "`word`");
    EXPECT_EQ(after("formula", "x"), "$x$");
    EXPECT_EQ(after("heading", "word"), "= word");
    EXPECT_EQ(after("bulletList", "word"), "- word");
    EXPECT_EQ(after("numberedList", "word"), "+ word");
    EXPECT_EQ(after("comment", "word"), "// word");
    EXPECT_EQ(after("indent", "one\ntwo"), "  one\n  two");
    EXPECT_TRUE(after("table", "word").startsWith("word\n#table("));
    EXPECT_EQ(after("nothing", "word"), "(not known)");
}

TEST(TypstHighlighter, theMarksStayWithTheirText) {
    QTextDocument doc;
    doc.setPlainText("one\ntwo wrong\nthree");
    TypstHighlighter highlighter(&doc);
    Diagnostic error;
    error.start = 8;
    error.end = 13;
    error.line = 2;
    Diagnostic warning = error;
    warning.error = false;
    warning.start = 14;
    warning.end = 19;
    Diagnostic elsewhere;  // (no place in this text)
    highlighter.setDiagnostics({error, warning, elsewhere});
    EXPECT_EQ(highlighter.markedLines(), (QHash<int, int>{{1, 2}, {2, 1}}));
    QTextCursor c(&doc);
    c.insertText("zero\n");
    EXPECT_EQ(highlighter.markedLines(), (QHash<int, int>{{2, 2}, {3, 1}}));
    EXPECT_EQ(highlighter.positionOf(0), 13);
    EXPECT_EQ(highlighter.positionOf(2), -1);
    highlighter.setDiagnostics({});
    EXPECT_TRUE(highlighter.markedLines().isEmpty());
}

TEST(TypstLanguage, listsPairsAndLinks) {
    xqt::typst::TypstLanguage typst;
    QTextDocument doc("+ one");
    EXPECT_EQ(typst.run("newLine", doc, {5, 5})->caret, 8);
    EXPECT_EQ(doc.toPlainText(), "+ one\n+ ");
    doc.setPlainText("word");
    typst.typed(u'*', doc, {0, 4});
    EXPECT_EQ(doc.toPlainText(), "*word*");
    EXPECT_EQ(typst.link("https://typst.app", "Typst"), "#link(\"https://typst.app\")[Typst]");
}

TEST(TypstOutline, headingsAndLabelsButNotThoseInCodeOrComments) {
    const QString text = "= One <sec:one>\n// = no\n$ x $ <eq:x>\n```typ\n= no\n```\n== Two // why\n";
    const xqt::typst::TypstLanguage language;
    using L = xqt::source::Landmark;
    EXPECT_EQ(language.outline(text), (std::vector<L>{{"One", 1, 0},
                                                       {"sec:one", 0, 6},
                                                       {"eq:x", 0, static_cast<int>(text.indexOf("<eq:x>"))},
                                                       {"Two", 2, static_cast<int>(text.indexOf("== Two"))}}));
}
