/*
 * xournal-qt: a Markdown file shown as its source (MdRaw.h): lines as they are, in colours, over pages.
 *
 * @license GNU GPLv2 or later
 */
#include <algorithm>
#include <string>

#include <gtest/gtest.h>

#include "MdBookmarks.h"
#include "MdLayout.h"
#include "MdPaginate.h"
#include "MdRaw.h"
#include "MdTasks.h"

using namespace xqt::md;

namespace {
Style rawStyle() {
    Style s;
    s.family = "Monospace";
    s.size = 10;
    s.width = 400;
    s.plain = true;
    s.raw = true;
    return s;
}
std::string slice(const std::string& text) { return std::string(raw::MARKER) + "\n" + text; }

/// The colour of `what` in a slice (its first place after `after`); no colour: an empty one.
CodeSpan colourOf(const std::string& s, const std::string& what, const std::string& after = {}) {
    const size_t at = s.find(what, after.empty() ? 0 : s.find(after));
    EXPECT_NE(at, std::string::npos) << what;
    for (const CodeSpan& c: raw::colours(s)) {
        if (static_cast<size_t>(c.start) <= at && at + what.size() <= static_cast<size_t>(c.start + c.length)) {
            return c;
        }
    }
    return {};
}
bool coloured(const CodeSpan& c) { return c.length > 0; }
}  // namespace

TEST(MdRaw, theSourceIsLaidOutLineByLineAsItIs) {
    const std::string s = slice("# Title\n\n**bold** and `code`\n- [ ] task\n");
    const Document doc = parse(s);
    EXPECT_TRUE(doc.plain);
    EXPECT_TRUE(doc.raw);
    EXPECT_FALSE(parse(std::string(PLAIN_MARKER) + "\n# Title\n").raw) << "a .txt has no Markdown";
    const Layout lay = layout(doc, rawStyle());
    std::vector<std::string> lines;
    for (const Item& it: lay.items) {
        ASSERT_EQ(it.kind, Item::Kind::Text) << "no check box, rule or fill";
        lines.emplace_back(pango_layout_get_text(it.layout.get()));
    }
    EXPECT_EQ(lines, (std::vector<std::string>{"# Title", "", "**bold** and `code`", "- [ ] task", ""}));
    EXPECT_NEAR(lay.items[0].height, lay.items[2].height, 0.01) << "a heading is as high as any line";
}

TEST(MdRaw, theMarkdownIsInColours) {
    const std::string s = slice("# Title\n\nplain **bold** *slanted* `code` [name](https://example.org) $x^2$ a &amp; b\n\n"
                                "- item\n\n<!-- note -->\n\n~~gone~~\n");
    const CodeSpan title = colourOf(s, "Title");
    EXPECT_TRUE(title.bold);
    EXPECT_FALSE(coloured(colourOf(s, "plain")));
    EXPECT_TRUE(colourOf(s, "bold").bold);
    EXPECT_TRUE(colourOf(s, "slanted").italic);
    const CodeSpan mark = colourOf(s, "**");
    EXPECT_TRUE(coloured(mark));
    EXPECT_FALSE(mark.bold);
    EXPECT_EQ(colourOf(s, "- ", "b\n\n- item").color, mark.color) << "the list's mark";
    EXPECT_EQ(colourOf(s, "https://example.org").color, mark.color);
    for (const char* what: {"code", "name", "x^2", "note"}) {
        EXPECT_TRUE(coloured(colourOf(s, what))) << what;
        EXPECT_NE(colourOf(s, what).color, mark.color) << what;
    }
    // Sorted, none over another, none in the marker line (it is not shown)
    int at = static_cast<int>(raw::MARKER.size());
    for (const CodeSpan& c: raw::colours(s)) {
        EXPECT_GE(c.start, at);
        EXPECT_GT(c.length, 0);
        at = c.start + c.length;
    }
    EXPECT_LE(at, static_cast<int>(s.size()));
    EXPECT_TRUE(raw::colours("# not raw\n").empty());
}

TEST(MdRaw, codeHasItsLanguagesColours) {
    if (!highlightingAvailable()) {
        GTEST_SKIP() << "built without KSyntaxHighlighting";
    }
    // In a list: the code's lines are not one piece of the source
    const std::string s = slice("- item\n\n  ```python\n  def one():\n      return 2  # why\n  ```\n\ndef text\n");
    EXPECT_TRUE(coloured(colourOf(s, "def")));
    EXPECT_TRUE(coloured(colourOf(s, "return")));
    EXPECT_TRUE(coloured(colourOf(s, "# why")));
    EXPECT_NE(colourOf(s, "return").color, colourOf(s, "# why").color);
    EXPECT_FALSE(coloured(colourOf(s, "def text")));
    // On a page that starts in it
    const std::string next = std::string(raw::CONTINUATION) + " fence=```python -->\n  return 3\n  ```\n\nreturn text\n";
    EXPECT_EQ(colourOf(next, "return").color, colourOf(s, "return").color);
    EXPECT_FALSE(coloured(colourOf(next, "return text")));
}

TEST(MdRaw, frontMatterIsNoHeading) {
    const std::string s = slice("---\ntitle: Notes\n---\n\n# Real\n");
    EXPECT_NE(colourOf(s, "Notes").color, colourOf(s, "Real").color);
    EXPECT_TRUE(colourOf(s, "Real").bold);
}

TEST(MdRaw, itFlowsOverPagesAndJoinsToTheSameText) {
    // Code over several pages, in a list as well: every page knows that it starts in it
    std::string text = "# Start\n\n- item\n\n  ```cpp\n";
    for (int i = 0; i < 60; ++i) {
        text += "  int value" + std::to_string(i) + " = 1;  // # no heading\n";
    }
    text += "  ```\n\n# After\n\n";
    for (int i = 0; i < 60; ++i) {
        text += "line " + std::to_string(i) + "\n";
    }
    const auto frame = [](size_t) { return Frame{400, 200}; };
    const Pagination p = paginate(text, rawStyle(), frame);
    ASSERT_GE(p.slices.size(), 5u);
    EXPECT_EQ(join(p.slices), text);
    size_t inCode = 0;
    for (size_t i = 0; i < p.slices.size(); ++i) {
        const std::string& s = p.slices[i];
        EXPECT_TRUE(raw::isRaw(s)) << s;
        EXPECT_TRUE(isPlain(s));
        EXPECT_EQ(raw::asMarkdown(s).size(), s.size());
        if (i > 0 && s.find("fence=```cpp") != std::string::npos) {
            ++inCode;
            EXPECT_NE(s.find("no heading"), std::string::npos);
            for (const Block& b: raw::parseContent(s).root.children) {
                EXPECT_TRUE(b.kind != BlockKind::Heading || plainText(b) == "After") << plainText(b);
            }
        }
        if (s.find("# After") != std::string::npos) {
            EXPECT_TRUE(colourOf(s, "After").bold) << "the code ended before it";
        }
        if (s.find("line 59") != std::string::npos) {
            EXPECT_EQ(s.find("fence="), std::string::npos);
            EXPECT_FALSE(coloured(colourOf(s, "line 59")));
        }
    }
    EXPECT_GE(inCode, 2u);
    // A change: only its pages are made again, with the same result as all of them anew
    std::string changed = text;
    changed.erase(changed.find("```cpp"), 6);  // (what was code is text now, and the other way round)
    const Pagination again = paginate(changed, rawStyle(), frame, &p, &text);
    EXPECT_EQ(again.slices, paginate(changed, rawStyle(), frame).slices);
    EXPECT_EQ(join(again.slices), changed);
}

TEST(MdRaw, itsTasksAndBookmarksAreFoundWhereTheyAre) {
    const std::string s = slice("# Chapter\n\n<!-- xqt:bookmark -->\n\n## Part\n\n- [x] done\n");
    const auto tasks = tasks::find(s);
    ASSERT_EQ(tasks.size(), 1u);
    EXPECT_EQ(s[tasks[0].mark], 'x') << "a place in the slice";
    const auto page = bookmarks::ofPage(s);
    ASSERT_TRUE(page);
    EXPECT_EQ(page->label, "Part");
    const auto marks = bookmarks::find(s);
    ASSERT_EQ(marks.size(), 1u);
    EXPECT_EQ(marks[0].begin, s.find("<!-- xqt:bookmark"));
}
