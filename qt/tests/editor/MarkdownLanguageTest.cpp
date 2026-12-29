// Markdown in the source editor (MarkdownLanguage.h).
#include <QCoreApplication>
#include <QTextBlock>
#include <QTextLayout>
#include <gtest/gtest.h>

#include "MarkedText.h"
#include "editor/MarkdownLanguage.h"
#include "editor/SourceHighlighter.h"

using namespace xqt;

namespace {
struct MarkdownLanguageTest: ::testing::Test, test::MarkedText {
    MarkdownLanguage markdown;
    QString run(const char* command, const QString& text) {
        const source::Selection s = set(text);
        return shown(markdown.at(doc, s.caret).run(command, doc, s).value_or(s));
    }
};
}  // namespace

TEST_F(MarkdownLanguageTest, commandsAreTheToolsOfTheOtherEditors) {
    EXPECT_EQ(run("strong", "ä <word| b"), "ä **<word|** b");
    EXPECT_EQ(run("strong", "ä **<word|** b"), "ä <word| b");
    doc.undo();  // (one step)
    EXPECT_EQ(doc.toPlainText(), "ä **word** b");
    EXPECT_EQ(run("heading2", "Ti|tle"), "## Ti|tle");
    EXPECT_EQ(run("paragraph", "## Ti|tle"), "Ti|tle");
    EXPECT_EQ(run("comment", "te|xt"), "<!-- te|xt -->");
    EXPECT_EQ(run("strong", "```py\n<x|\n```"), "```py\n<x|\n```") << "code has no bold";
    EXPECT_EQ(run("comment", "```py\nx|\n```"), "```py\n# x|\n```");
}

TEST_F(MarkdownLanguageTest, listsGoOn) {
    EXPECT_EQ(run("newLine", "- [x] done|"), "- [x] done\n- [ ] |");
    EXPECT_EQ(run("newLine", "- [ ] a\n- [ ] |"), "- [ ] a\n\n|") << "or it would go on with the item";
    doc.undo();
    EXPECT_EQ(doc.toPlainText(), "- [ ] a\n- [ ] ");
    EXPECT_EQ(run("newLine", "|"), "\n|");
    EXPECT_EQ(run("newLine", "> said|"), "> said\n> |");
    EXPECT_EQ(run("indent", "1. a\n2. |b"), "1. a\n   1. |b") << "as far in as Markdown needs it";
    EXPECT_EQ(run("plainLine", "- a|"), "- a\n|");
}

TEST_F(MarkdownLanguageTest, theMarkdownIsInColours) {
    doc.setPlainText("Zürich **bold**\n\n# Title");
    markdown.highlight(&doc);
    QCoreApplication::processEvents();
    const auto at = [&](int line, int place) {
        for (const auto& f: doc.findBlockByNumber(line).layout()->formats()) {
            if (place >= f.start && place < f.start + f.length) {
                return f.format;
            }
        }
        return QTextCharFormat();
    };
    EXPECT_FALSE(at(0, 3).hasProperty(QTextFormat::ForegroundBrush));
    EXPECT_EQ(at(0, 9).fontWeight(), QFont::Bold);
    EXPECT_TRUE(at(0, 7).hasProperty(QTextFormat::ForegroundBrush)) << "the marks";
    EXPECT_TRUE(at(2, 3).hasProperty(QTextFormat::ForegroundBrush)) << "the heading";
}

TEST_F(MarkdownLanguageTest, theOutlineIsItsHeadings) {
    const QString text = "---\ntitle: x\n---\n# One #\n\nWords\nUnder\n===\n\n- item\n---\n```sh\n# no\n```\n### Three {#sec:a}\n#no\n";
    using L = source::Landmark;
    EXPECT_EQ(markdown.outline(text),
              (std::vector<L>{{"One", 1, static_cast<int>(text.indexOf("# One"))},
                              {"Under", 1, static_cast<int>(text.indexOf("Under"))},
                              {"Three", 3, static_cast<int>(text.indexOf("### Three"))}}));
    EXPECT_TRUE(markdown.outline("").empty());
}
