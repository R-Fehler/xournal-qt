// Code in a source (SourceCode.h), brackets, Home, and the colours of a whole text.
#include <QCoreApplication>
#include <QTextBlock>
#include <QTextLayout>
#include <gtest/gtest.h>

#include "MarkedText.h"
#include "editor/SourceCode.h"
#include "editor/SourceHighlighter.h"

using namespace xqt;

namespace {
struct SourceCodeTest: ::testing::Test, test::MarkedText {
    QString run(const SourceLanguage& language, const char* command, const QString& text) {
        const source::Selection s = set(text);
        return shown(language.at(doc, s.caret).run(command, doc, s).value_or(s));
    }
    QString pair(const QString& text) {
        const auto b = source::bracketsAt(doc, set(text).caret);
        return b ? QStringLiteral("%1 %2").arg(b->first).arg(b->second) : QStringLiteral("none");
    }
};
/// Markup with code in ``` lines
struct Marked: SourceLanguage {
    QString commentMark() const override { return QStringLiteral("//"); }
    std::vector<source::CodeBlock> codeBlocks(const QString& text) const override {
        return source::codeBlocks(text, false);
    }
};
}  // namespace

TEST_F(SourceCodeTest, blocksOfCodeAreFound) {
    const QString text = "a\n```py\nx = 1\ny\n```\n~~~\nb\n```\n~~~\n````c++\nz";
    const auto blocks = source::codeBlocks(text, false);
    ASSERT_EQ(blocks.size(), 3u);
    EXPECT_EQ(blocks[0].language, "py");
    EXPECT_EQ(text.mid(blocks[0].start, blocks[0].end - blocks[0].start), "x = 1\ny");
    EXPECT_EQ(text.mid(blocks[1].start, blocks[1].end - blocks[1].start), "b\n```");
    EXPECT_EQ(blocks[2].language, "c++");
    EXPECT_EQ(text.mid(blocks[2].start, blocks[2].end - blocks[2].start), "z") << "not closed";
    // Typst's begin after other text, too
    EXPECT_EQ(source::codeBlocks("#figure(```rust\nfn\n```)", true).size(), 1u);
    EXPECT_EQ(source::codeBlocks("#figure(```rust\nfn", false).size(), 0u);
    EXPECT_EQ(source::codeBlocks("a ```rust let``` b\nc", true).size(), 0u) << "within a line";
}

TEST_F(SourceCodeTest, theKeysGoByTheCodesLanguage) {
    Marked marked;
    EXPECT_EQ(run(marked, "comment", "te|xt\n```py\nx\n```"), "// te|xt\n```py\nx\n```");
    EXPECT_EQ(run(marked, "comment", "```py\nx|\n```"), "```py\n# x|\n```");
    EXPECT_EQ(run(marked, "comment", "```css\n  a|b\n```"), "```css\n  /* a|b */\n```");
    EXPECT_EQ(run(marked, "comment", "```css\n  /* ab| */\n```"), "```css\n  ab|\n```");
    EXPECT_EQ(run(marked, "newLine", "```py\nif x:|\n```"), "```py\nif x:\n  |\n```");
    EXPECT_EQ(run(marked, "newLine", "note:|"), "note:\n|");
    EXPECT_EQ(run(marked, "newLine", "```c\n- a|\n```"), "```c\n- a\n|\n```") << "no list";
    EXPECT_EQ(run(marked, "newLine", "- a|"), "- a\n- |");
}

TEST_F(SourceCodeTest, bracketsHaveTheirOtherHalf) {
    EXPECT_EQ(pair("|(a (b)\nc)"), "0 8");
    EXPECT_EQ(pair("(a (b)\nc)|"), "0 8");
    EXPECT_EQ(pair("(a (|b)\nc)"), "3 5");
    EXPECT_EQ(pair("(a|"), "none");
    EXPECT_EQ(pair("(|a"), "none");
    EXPECT_EQ(pair("a \\(|b)"), "none") << "escaped";
}

TEST_F(SourceCodeTest, homeGoesToTheTextThenToTheLine) {
    EXPECT_EQ(source::homeOf(doc, set("a\n  te|xt").caret), 4);
    EXPECT_EQ(source::homeOf(doc, set("a\n  |text").caret), 2);
    EXPECT_EQ(source::homeOf(doc, set("a\n|  text").caret), 4);
}

TEST_F(SourceCodeTest, aFileOfCodeHasItsColoursAlsoAfterAChange) {
    if (!source::coloursAvailable()) {
        GTEST_SKIP() << "built without KSyntaxHighlighting";
    }
    doc.setPlainText("ä = 1\nreturn x");
    CodeLanguage("python", true).highlight(&doc);
    const auto coloured = [&](int line, int at) {
        QCoreApplication::processEvents();
        for (const auto& f: doc.findBlockByNumber(line).layout()->formats()) {
            if (at >= f.start && at < f.start + f.length) {
                return f.format.foreground().color() != QColor(Qt::black) && f.format.hasProperty(QTextFormat::ForegroundBrush);
            }
        }
        return false;
    };
    EXPECT_TRUE(coloured(1, 0)) << "the keyword";
    QTextCursor c(&doc);
    c.insertText("# ");
    c.insertText("one\n");
    EXPECT_TRUE(coloured(0, 3)) << "the comment";
    EXPECT_TRUE(coloured(2, 0)) << "the keyword, a line further down";
}
