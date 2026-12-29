// What the source editor's keys do to a text (SourceEdit.h), the plain language, and the marks in a text.
#include <QTextCursor>
#include <QTextDocument>

#include <gtest/gtest.h>

#include "editor/SourceEdit.h"
#include "editor/SourceHighlighter.h"
#include "editor/SourceLanguage.h"

using namespace xqt;

namespace {
struct SourceEditTest: ::testing::Test {
    QTextDocument doc;
    source::Selection set(const QString& marked) {
        // "|" the caret, "<" the anchor
        QString text = marked;
        const qsizetype caret = text.indexOf(u'|');
        const qsizetype anchor = text.indexOf(u'<');
        const auto before = [&](qsizetype at, qsizetype other) { return at - (other >= 0 && other < at ? 1 : 0); };
        const source::Selection s{static_cast<int>(before(anchor < 0 ? caret : anchor, anchor < 0 ? -1 : caret)),
                                static_cast<int>(before(caret, anchor))};
        text.remove(u'|').remove(u'<');
        doc.setPlainText(text);
        return s;
    }
    QString shown(const source::Selection& s) const {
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
    EXPECT_EQ(shown(source::indent(doc, set("a|b"))), "a |b");
    EXPECT_EQ(shown(source::indent(doc, set("|ab"))), "  |ab");
    EXPECT_EQ(shown(source::indent(doc, set("<one\n\ntwo|"))), "  <one\n\n  two|");
    EXPECT_EQ(shown(source::unindent(doc, set("<  one\n two|"))), "<one\ntwo|");
    doc.undo();  // (one step for all lines)
    EXPECT_EQ(doc.toPlainText(), "  one\n two");
}

TEST_F(SourceEditTest, enterKeepsTheIndentAndGoesOnWithAList) {
    EXPECT_EQ(shown(source::newLine(doc, set("  text|"))), "  text\n  |");
    EXPECT_EQ(shown(source::newLine(doc, set("- item|"))), "- item\n- |");
    EXPECT_EQ(shown(source::newLine(doc, set("- item\n- |"))), "- item\n|");
    EXPECT_EQ(shown(source::newLine(doc, set("#table(|"))), "#table(\n  |");
}

TEST_F(SourceEditTest, signsAroundTheSelectionAndAwayAgain) {
    EXPECT_EQ(shown(source::surround(doc, set("a <word| b"), "*")), "a *<word|* b");
    EXPECT_EQ(shown(source::surround(doc, set("a *<word|* b"), "*")), "a <word| b");
    EXPECT_EQ(shown(source::surround(doc, set("a | b"), "$")), "a $|$ b");
}

TEST_F(SourceEditTest, commentsAndBack) {
    EXPECT_EQ(shown(source::toggleComment(doc, set("<one\n  two|"), "//")), "// <one\n//   two|");
    EXPECT_EQ(shown(source::toggleComment(doc, set("// one|"), "//")), "one|");
}

TEST_F(SourceEditTest, headingsGoDeeperAndBackToText) {
    EXPECT_EQ(shown(source::heading(doc, set("Intro|"), u'=')), "= Intro|");
    EXPECT_EQ(shown(source::heading(doc, set("= Intro|"), u'=')), "== Intro|");
    EXPECT_EQ(shown(source::heading(doc, set("=== Intro|"), u'=')), "Intro|");
}

TEST_F(SourceEditTest, listsAndBack) {
    EXPECT_EQ(shown(source::toggleList(doc, set("<one\n\ntwo|"), "- ")), "- <one\n\n- two|");
    EXPECT_EQ(shown(source::toggleList(doc, set("<- one\n- two|"), "- ")), "<one\ntwo|");
    EXPECT_EQ(shown(source::toggleList(doc, set("- one|"), "+ ")), "+ one|") << "the other kind of list";
}

TEST_F(SourceEditTest, aSnippetSelectsItsFirstPlaceToFillIn) {
    set("Text #hea| more");
    EXPECT_EQ(shown(source::insertSnippet(doc, 6, 9, "heading[${body}]")), "Text #heading[<body|] more");
    doc.undo();  // (one step)
    EXPECT_EQ(doc.toPlainText(), "Text #hea more");
    set("  x|");
    EXPECT_EQ(shown(source::insertSnippet(doc, 3, 3, "#figure(\n  image(\"${}\"),\n)")),
              "  x#figure(\n    image(\"|\"),\n  )")
            << "its lines as far in as the line, the cursor where there is nothing to fill in";
    set("|");
    EXPECT_EQ(shown(source::insertSnippet(doc, 0, 0, "@key")), "@key|");
}

TEST_F(SourceEditTest, theTextKeepsItsNoBreakSpaces) {
    doc.setPlainText(QStringLiteral("a\u00a0b\nc"));
    EXPECT_EQ(source::textOf(doc), QStringLiteral("a\u00a0b\nc"));
}

TEST_F(SourceEditTest, linesMoveWithTheirSelection) {
    EXPECT_EQ(shown(source::moveLines(doc, set("one\ntw|o\nthree"), true)), "one\nthree\ntw|o");
    EXPECT_EQ(shown(source::moveLines(doc, set("one\ntw|o\nthree"), false)), "tw|o\none\nthree");
    EXPECT_EQ(shown(source::moveLines(doc, set("<one\ntwo|\nthree"), true)), "three\n<one\ntwo|");
    doc.undo();  // (one step)
    EXPECT_EQ(doc.toPlainText(), "one\ntwo\nthree");
    EXPECT_EQ(shown(source::moveLines(doc, set("one\ntw|o"), true)), "one\ntw|o") << "the last one stays";
    EXPECT_EQ(shown(source::moveLines(doc, set("<one\n|two"), true)), "two\n<one|") << "up to the start of the next";
}

TEST_F(SourceEditTest, linesAreCopiedAndDeleted) {
    EXPECT_EQ(shown(source::copyLines(doc, set("o|ne\ntwo"), true)), "one\no|ne\ntwo");
    EXPECT_EQ(shown(source::copyLines(doc, set("o|ne\ntwo"), false)), "o|ne\none\ntwo");
    EXPECT_EQ(shown(source::deleteLines(doc, set("one\ntw|o\nthree"))), "one\nth|ree");
    EXPECT_EQ(shown(source::deleteLines(doc, set("one\ntw|o"))), "on|e");
    EXPECT_EQ(shown(source::deleteLines(doc, set("on|e"))), "|");
    EXPECT_EQ(shown(source::deleteLines(doc, set("<one\ntwo|\nthree"))), "thr|ee");
}

TEST_F(SourceEditTest, linesAreSelectedOneAfterTheOther) {
    source::Selection s = source::wholeLines(doc, set("one\nt|wo\nthree\nfour"));
    EXPECT_EQ(shown(s), "one\n<two\n|three\nfour");
    EXPECT_EQ(shown(source::wholeLines(doc, s)), "one\n<two\nthree\n|four");
}

TEST_F(SourceEditTest, aLineOpensBelowOrAbove) {
    EXPECT_EQ(shown(source::openLine(doc, set("  o|ne\ntwo"), true)), "  one\n  |\ntwo");
    EXPECT_EQ(shown(source::openLine(doc, set("  o|ne\ntwo"), false)), "  |\n  one\ntwo");
}

TEST_F(SourceEditTest, headingsOfALevel) {
    EXPECT_EQ(shown(source::headingOf(doc, set("Intro|"), u'=', 2)), "== Intro|");
    EXPECT_EQ(shown(source::headingOf(doc, set("= Intro|"), u'=', 2)), "== Intro|");
    EXPECT_EQ(shown(source::headingOf(doc, set("== Intro|"), u'=', 2)), "Intro|");
    EXPECT_EQ(shown(source::headingOf(doc, set("== Intro|"), u'=', 0)), "Intro|");
    EXPECT_EQ(shown(source::headingOf(doc, set("Intro|"), u'=', 0)), "Intro|");
}

TEST_F(SourceEditTest, commentsWithTheMarkOfTheLanguage) {
    EXPECT_EQ(shown(source::toggleComment(doc, set("  a = 1|"), "#")), "  # a = 1|");
    EXPECT_EQ(shown(source::toggleComment(doc, set("  # a = 1|"), "#")), "  a = 1|");
}

TEST_F(SourceEditTest, aBlockGoesOnALineOfItsOwn) {
    set("text|");
    EXPECT_EQ(source::onOwnLine(doc, 4, "x"), "\nx");
    EXPECT_EQ(source::onOwnLine(doc, 0, "x"), "x");
}

TEST_F(SourceEditTest, plainTextHasItsCommandsAndNoOthers) {
    const SourceLanguage plain;
    EXPECT_EQ(shown(*plain.run("indent", doc, set("|ab"))), "  |ab");
    EXPECT_FALSE(plain.run("comment", doc, set("ab|")));
    EXPECT_FALSE(plain.run("strong", doc, set("ab|")));
    EXPECT_EQ(doc.toPlainText(), "ab");
}

TEST(SourceHighlighter, marksStayWithTheirText) {
    QTextDocument doc;
    doc.setPlainText("one\ntwo wrong\nthree");
    SourceHighlighter highlighter(&doc);
    highlighter.setMarks({{8, 13, true, 0}, {14, 19, false, 4}});
    EXPECT_EQ(highlighter.markedLines(), (QHash<int, int>{{1, 2}, {2, 1}}));
    QTextCursor c(&doc);
    c.insertText("zero\n");
    EXPECT_EQ(highlighter.markedLines(), (QHash<int, int>{{2, 2}, {3, 1}}));
    EXPECT_EQ(highlighter.positionOf(4), 19);
    EXPECT_EQ(highlighter.positionOf(1), -1);
}
