/*
 * xournal-qt: selecting and copying the text a Markdown box shows (MdSelect.h).
 *
 * @license GNU GPLv2 or later
 */
#include <memory>
#include <string>

#include <gtest/gtest.h>

#include "model/Font.h"
#include "model/Text.h"
#include "util/Matrix.h"

#include "MdBox.h"
#include "MdPaginate.h"
#include "MdSelect.h"

using namespace xqt::md;

namespace {

std::unique_ptr<Text> makeBox(const std::string& source, double width = 400) {
    auto t = std::make_unique<Text>();
    t->setText(source);
    t->setFont(XojFont("Sans", 12));
    t->setColor(Color(0, 0, 0));
    t->setWrap(width);
    t->setTransformation(xoj::util::Matrix::TRANSLATION(50, 40));
    return t;
}

/// The middle of where a text is shown the first time
std::pair<double, double> middleOf(const Text& t, const std::string& shown) {
    const auto found = findText(t, shown);
    EXPECT_FALSE(found.empty()) << shown;
    return found.empty() ? std::pair{0.0, 0.0}
                         : std::pair{found.front().x + found.front().width / 2, found.front().y + found.front().height / 2};
}
std::string wordOn(const Text& t, const std::string& shown, bool line = false) {
    const auto [x, y] = middleOf(t, shown);
    const auto word = wordAt(t, x, y, line);
    return word ? copiedText(t, *word, false, false) : std::string("-");
}
std::string allText(const std::string& source) {
    const auto t = makeBox(source);
    const auto all = allOf(*t);
    return all ? copiedText(*t, *all, true, false) : std::string("-");
}

}  // namespace

TEST(MdSelect, theWordAndTheLineAtAPoint) {
    const auto t = makeBox("# The title\n\nSome **bold** text, don't stop here: it is long enough to be wrapped onto a "
                           "second line of the box, `code` and a [link](https://example.org).\n");
    EXPECT_EQ(wordOn(*t, "title"), "title");
    EXPECT_EQ(wordOn(*t, "bold"), "bold") << "no marks";
    EXPECT_EQ(wordOn(*t, "don"), "don't") << "one word";
    EXPECT_EQ(wordOn(*t, "t stop"), "stop");
    EXPECT_EQ(wordOn(*t, "'t"), "don't") << "from its end too";
    EXPECT_EQ(wordOn(*t, "link"), "link") << "not its address";
    EXPECT_EQ(wordOn(*t, "bold", true).rfind("Some bold text, don't stop here", 0), 0u) << "the line";
    EXPECT_EQ(wordOn(*t, "bold", true).find("link"), std::string::npos) << "as drawn: not the lines after it";
    // The space between two words: the next one; beside the text and below it: nothing
    const auto [x, y] = middleOf(*t, "Some bold");
    const double space = findText(*t, "Some").front().x + findText(*t, "Some").front().width + 0.5;
    const auto next = wordAt(*t, space, y, false);
    ASSERT_TRUE(next);
    EXPECT_EQ(copiedText(*t, *next, false, false), "bold");
    EXPECT_FALSE(wordAt(*t, 45, y, false)) << "the margin";
    EXPECT_FALSE(wordAt(*t, 300, middleOf(*t, "title").second, false)) << "beside a short line";
    EXPECT_FALSE(wordAt(*t, 100, 900, false)) << "below the text";
}

TEST(MdSelect, aRangeIsMarkedWhereItIsDrawn) {
    const auto t = makeBox("First paragraph.\n\nSecond paragraph.\n");
    const auto first = findText(*t, "paragraph").front();
    const auto second = findText(*t, "paragraph").back();
    const auto from = placeNear(*t, first.x + 0.5, first.y + first.height / 2);
    const auto to = placeNear(*t, second.x + second.width - 0.5, second.y + second.height / 2);
    ASSERT_TRUE(from && to);
    EXPECT_EQ(copiedText(*t, {*from, *to}, true, false), "paragraph.\n\nSecond paragraph");
    const auto rects = placeRects(*t, {*from, *to});
    ASSERT_EQ(rects.size(), 2u) << "one per line";
    EXPECT_NEAR(rects[0].x, first.x, 1);
    EXPECT_NEAR(rects[1].x + rects[1].width, second.x + second.width, 1);
    // Far away: the nearest place
    EXPECT_EQ(placeNear(*t, 0, 0), allOf(*t)->first);
    EXPECT_EQ(placeNear(*t, 2000, 2000), allOf(*t)->second);
}

TEST(MdSelect, whatIsCopiedIsWhatIsRead) {
    EXPECT_EQ(allText("# Title\n\nA *b* `c` [d](e).\n\n---\n\nEnd &amp; more\\\nnext line\n"),
              "Title\n\nA b c d.\n\nEnd & more\nnext line");
    EXPECT_EQ(allText("- one\n- two\n  - deep\n\n3. three\n4. four\n\n- [ ] open\n- [x] done\n"),
              "\u2022 one\n\u2022 two\n\u25E6 deep\n\n3. three\n4. four\n\n[ ] open\n[x] done");
    EXPECT_EQ(allText("| a | b |\n|---|---|\n| 1 |   |\n|   | 4 |\n"), "a\tb\n1\t\n\t4") << "a tab between cells";
    EXPECT_EQ(allText("```cpp\nint a;\n\n  int b;\n```\n"), "int a;\n\n  int b;");
    EXPECT_EQ(allText("So $a^2$ is.\n"), "So $a^2$ is.") << "a formula as it is written";
    EXPECT_EQ(allText("<!-- xqt:plain -->\na *b*\n\n\tc\n"), "a *b*\n\n\tc") << "a plain text as it is";
    EXPECT_EQ(allText(""), "-");
    EXPECT_EQ(allText("---\n"), "-") << "nothing to select";
}

TEST(MdSelect, aPartOfAListHasNoMarkerButItsNextItemsHave) {
    const auto t = makeBox("1. first item\n2. second item\n");
    EXPECT_EQ(wordOn(*t, "first"), "first");
    const auto all = allOf(*t);
    ASSERT_TRUE(all);
    auto [from, to] = *all;
    from.index = 6;
    EXPECT_EQ(copiedText(*t, {from, to}, true, false), "item\n2. second item");
}

// The pages of a text put together again: what a page repeats from the one before is not copied twice
TEST(MdSelect, theTextOfSeveralPagesReadsOn) {
    std::string words;
    for (int i = 0; i < 400; ++i) {
        words += "word" + std::to_string(i) + (i % 9 == 8 ? "\n" : " ");
    }
    std::string rows = "| name | value |\n|---|---|\n";
    std::string shownRows = "name\tvalue";
    std::string items, shownItems;
    std::string code, plain;
    for (int i = 0; i < 60; ++i) {
        const std::string n = std::to_string(i);
        rows += "| r" + n + " | v" + n + " |\n";
        shownRows += "\nr" + n + "\tv" + n;
        items += "- item " + n + "\n";
        shownItems += (i ? "\n\u2022 item " : "\u2022 item ") + n;
        code += "line " + n + ";\n";
    }
    const auto joined = [](const std::string& source, bool isPlainText = false) {
        Style style;
        style.plain = isPlainText;
        const Pagination pages =
                paginate(source, style, [](size_t) { return Frame{400, 300}; });
        EXPECT_GT(pages.slices.size(), 1u);
        std::string out;
        for (size_t i = 0; i < pages.slices.size(); ++i) {
            const auto t = makeBox(pages.slices[i]);
            const auto all = allOf(*t);
            if (!all) {
                continue;
            }
            out += i ? betweenPages(pages.slices[i - 1], pages.slices[i]) : "";
            out += copiedText(*t, *all, true, i > 0);
        }
        return out;
    };
    const auto flat = [](std::string s) {
        for (char& c: s) {
            c = c == '\n' ? ' ' : c;
        }
        while (!s.empty() && s.back() == ' ') {
            s.pop_back();
        }
        return s;
    };
    EXPECT_EQ(joined(words), flat(words)) << "one paragraph";
    EXPECT_EQ(joined(rows), shownRows) << "the header once";
    EXPECT_EQ(joined(items), shownItems);
    EXPECT_EQ(joined("```\n" + code + "```\n"), code.substr(0, code.size() - 1)) << "no fence";
    EXPECT_EQ(joined(code + "\n" + code, true), code + "\n" + code.substr(0, code.size() - 1)) << "a plain text";
}
