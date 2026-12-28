// The source editor's parts without the compiler: the colours (TypstTokens.h, TypstHighlighter.h) and what the keys do
// (SourceEdit.h).
#include <QStringList>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>

#include <gtest/gtest.h>

#include "typst/SourceEdit.h"
#include "typst/TypstHighlighter.h"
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

namespace {
struct SourceEditTest: ::testing::Test {
    QTextDocument doc;
    edit::Selection set(const QString& marked) {
        // "|" the caret, "<" the anchor
        QString text = marked;
        const qsizetype caret = text.indexOf(u'|');
        const qsizetype anchor = text.indexOf(u'<');
        const auto before = [&](qsizetype at, qsizetype other) { return at - (other >= 0 && other < at ? 1 : 0); };
        const edit::Selection s{static_cast<int>(before(anchor < 0 ? caret : anchor, anchor < 0 ? -1 : caret)),
                                static_cast<int>(before(caret, anchor))};
        text.remove(u'|').remove(u'<');
        doc.setPlainText(text);
        return s;
    }
    QString shown(const edit::Selection& s) const {
        QString text = doc.toPlainText();
        if (s.anchor == s.caret) {
            return text.insert(s.caret, u'|');
        }
        const bool forward = s.anchor < s.caret;
        text.insert(std::max(s.anchor, s.caret), forward ? u'|' : u'<');
        return text.insert(std::min(s.anchor, s.caret), forward ? u'<' : u'|');
    }
};
}  // namespace

TEST_F(SourceEditTest, tabGoesToTheNextStopAndMovesSelectedLines) {
    EXPECT_EQ(shown(edit::indent(doc, set("a|b"))), "a |b");
    EXPECT_EQ(shown(edit::indent(doc, set("|ab"))), "  |ab");
    EXPECT_EQ(shown(edit::indent(doc, set("<one\n\ntwo|"))), "  <one\n\n  two|");
    EXPECT_EQ(shown(edit::unindent(doc, set("<  one\n two|"))), "<one\ntwo|");
    doc.undo();  // (one step for all lines)
    EXPECT_EQ(doc.toPlainText(), "  one\n two");
}

TEST_F(SourceEditTest, enterKeepsTheIndentAndGoesOnWithAList) {
    EXPECT_EQ(shown(edit::newLine(doc, set("  text|"))), "  text\n  |");
    EXPECT_EQ(shown(edit::newLine(doc, set("- item|"))), "- item\n- |");
    EXPECT_EQ(shown(edit::newLine(doc, set("- item\n- |"))), "- item\n|");
    EXPECT_EQ(shown(edit::newLine(doc, set("#table(|"))), "#table(\n  |");
}

TEST_F(SourceEditTest, signsAroundTheSelectionAndAwayAgain) {
    EXPECT_EQ(shown(edit::surround(doc, set("a <word| b"), "*")), "a *<word|* b");
    EXPECT_EQ(shown(edit::surround(doc, set("a *<word|* b"), "*")), "a <word| b");
    EXPECT_EQ(shown(edit::surround(doc, set("a | b"), "$")), "a $|$ b");
}

TEST_F(SourceEditTest, commentsAndBack) {
    EXPECT_EQ(shown(edit::toggleComment(doc, set("<one\n  two|"))), "// <one\n//   two|");
    EXPECT_EQ(shown(edit::toggleComment(doc, set("// one|"))), "one|");
}

TEST_F(SourceEditTest, headingsGoDeeperAndBackToText) {
    EXPECT_EQ(shown(edit::heading(doc, set("Intro|"))), "= Intro|");
    EXPECT_EQ(shown(edit::heading(doc, set("= Intro|"))), "== Intro|");
    EXPECT_EQ(shown(edit::heading(doc, set("=== Intro|"))), "Intro|");
}

TEST_F(SourceEditTest, listsAndBack) {
    EXPECT_EQ(shown(edit::toggleList(doc, set("<one\n\ntwo|"), "- ")), "- <one\n\n- two|");
    EXPECT_EQ(shown(edit::toggleList(doc, set("<- one\n- two|"), "- ")), "<one\ntwo|");
    EXPECT_EQ(shown(edit::toggleList(doc, set("- one|"), "+ ")), "+ one|") << "the other kind of list";
}

TEST_F(SourceEditTest, aSnippetSelectsItsFirstPlaceToFillIn) {
    set("Text #hea| more");
    EXPECT_EQ(shown(edit::insertSnippet(doc, 6, 9, "heading[${body}]")), "Text #heading[<body|] more");
    doc.undo();  // (one step)
    EXPECT_EQ(doc.toPlainText(), "Text #hea more");
    set("  x|");
    EXPECT_EQ(shown(edit::insertSnippet(doc, 3, 3, "#figure(\n  image(\"${}\"),\n)")),
              "  x#figure(\n    image(\"|\"),\n  )")
            << "its lines as far in as the line, the cursor where there is nothing to fill in";
    set("|");
    EXPECT_EQ(shown(edit::insertSnippet(doc, 0, 0, "@key")), "@key|");
}

TEST_F(SourceEditTest, theTextKeepsItsNoBreakSpaces) {
    doc.setPlainText(QStringLiteral("a\u00a0b\nc"));
    EXPECT_EQ(edit::textOf(doc), QStringLiteral("a\u00a0b\nc"));
}
