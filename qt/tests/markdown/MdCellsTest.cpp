// Cells in a Markdown text and what the app writes below them (MdCells.h, qt/docs/features/calc-cells.md): only what it wrote
// itself is ever replaced or removed. And the changes that go with an edit (MdEditSet.h).
#include <random>
#include <string>

#include <gtest/gtest.h>

#include "MdCells.h"
#include "MdDocument.h"
#include "MdEditSet.h"

using namespace xqt::md;
using cells::Cell;
using Output = cells::Cell::Output;

namespace {
const std::string BODY = "$$\nF = 12\n$$";

/// The text with `body` written below cell `i`
std::string written(const std::string& text, const std::string& body = BODY, size_t i = 0) {
    const auto all = cells::find(text);
    if (i >= all.size()) {
        return "no cell";
    }
    const auto change = cells::write(text, all[i], body);
    return change ? applied(text, {*change}) : text;
}
std::string crlf(std::string s) {
    for (size_t at = 0; (at = s.find('\n', at)) != std::string::npos; at += 2) {
        s.insert(at, "\r");
    }
    return s;
}
}  // namespace

TEST(MdCells, findsCellsAndTheirCode) {
    const std::string text = "# T\n\n```calc\nF = 12\nA = 3\n```\n\nand\n\n~~~js\nlog(1)\n~~~\n\n```cpp\nint x;\n```\n";
    const auto all = cells::find(text);
    ASSERT_EQ(all.size(), 2U);
    EXPECT_EQ(all[0].language, "calc");
    EXPECT_EQ(all[0].code, "F = 12\nA = 3\n");
    EXPECT_EQ(text.substr(all[0].begin, all[0].end - all[0].begin), "```calc\nF = 12\nA = 3\n```");
    EXPECT_EQ(text.substr(all[0].codeBegin, all[0].codeEnd - all[0].codeBegin), "F = 12\nA = 3\n");
    EXPECT_EQ(all[1].language, "js");
    EXPECT_EQ(all[1].code, "log(1)\n");
    EXPECT_EQ(all[0].output, Output::None);
}

TEST(MdCells, onlyBlocksOfTheTextItself) {
    // An example in a longer fence, one in a list, in a quote, one still being typed, words that begin so
    for (const std::string text: {"````md\n```calc\nF = 1\n```\n````\n", "- a\n\n  ```calc\n  F = 1\n  ```\n", "1. a\n\n   ```calc\n   F = 1\n   ```\n",
                                  "> ```calc\n> F = 1\n> ```\n", "```calc\nF = 1\n", "```calc", "```calculus\nF\n```\n", "`calc`\n", "",
                                  "    ```calc\n    F = 1\n    ```\n"}) {
        EXPECT_TRUE(cells::find(text).empty()) << text;
    }
    // Not at the left edge, a longer fence, words after the language, nothing in it
    EXPECT_EQ(cells::find("  ```calc\n  F = 1\n   A\n  ```\n").at(0).code, "F = 1\n A\n");
    EXPECT_EQ(cells::find("````calc\n```\n````\n").at(0).code, "```\n");
    EXPECT_EQ(cells::find("``` calc title\nF = 1\n```\n").size(), 1U);
    EXPECT_EQ(cells::find("```calc\n```").at(0).code, "");
    EXPECT_EQ(cells::find("```calc\n\n\nF = 1\n\n```\n").at(0).code, "\n\nF = 1\n\n");
}

TEST(MdCells, writesBelowTheCell) {
    const std::string sum = cells::checksum(BODY);
    const std::string output = "<!-- xqt:result " + sum + " -->\n\n" + BODY + "\n\n<!-- /xqt:result -->";
    EXPECT_EQ(written("```calc\nF = 12\n```\n\nText\n"), "```calc\nF = 12\n```\n\n" + output + "\n\nText\n");
    EXPECT_EQ(written("```calc\nF = 12\n```\nText\n"), "```calc\nF = 12\n```\n\n" + output + "\n\nText\n");  // (no empty line before it)
    EXPECT_EQ(written("```calc\nF = 12\n```\n"), "```calc\nF = 12\n```\n\n" + output + "\n");
    EXPECT_EQ(written("```calc\nF = 12\n```"), "```calc\nF = 12\n```\n\n" + output);  // (no line break at the end)
}

TEST(MdCells, writtenIsFoundAndWritingAgainChangesNothing) {
    for (const std::string& text: std::vector<std::string>{"```calc\nF = 12\n```", "```calc\nF = 12\n```\n", "a\n\n```calc\nF = 12\n```\nb\n", "~~~~calc\nF = 12\n~~~~\n\n\n\n# H\n",
                                                           crlf("a\n\n```calc\nF = 12\n```\n\nb\n"), "---\ntitle: x\n---\n\n```calc\nF = 12\n```\n"}) {
        const std::string once = written(text);
        const auto all = cells::find(once);
        ASSERT_EQ(all.size(), 1U) << once;
        EXPECT_EQ(all[0].output, Output::Ours) << once;
        EXPECT_EQ(all[0].body, BODY);
        EXPECT_FALSE(cells::write(once, all[0], BODY)) << once;
        // Another result takes its place, and none takes all of it away
        const std::string other = written(once, "$$\nF = 13\n$$");
        EXPECT_EQ(written(text, "$$\nF = 13\n$$"), other);
        EXPECT_EQ(written(other), once);
        const std::string none = written(once, "");
        EXPECT_EQ(none.find("xqt:"), std::string::npos) << none;
        EXPECT_EQ(cells::find(none).at(0).output, Output::None);
    }
    EXPECT_EQ(written(written("a\n\n```calc\nF = 12\n```\n\nb\n"), ""), "a\n\n```calc\nF = 12\n```\n\nb\n");
    EXPECT_EQ(written(written("```calc\nF = 12\n```"), ""), "```calc\nF = 12\n```");
}

TEST(MdCells, lineBreaksOfTheFile) {
    const std::string text = written(crlf("```calc\nF = 12\n```\n\nb\n"));
    EXPECT_EQ(text, crlf(written("```calc\nF = 12\n```\n\nb\n")));
    // Converted by git or another editor: still the app's
    std::string lf;
    for (const char c: text) {
        lf += c == '\r' ? "" : std::string(1, c);
    }
    EXPECT_EQ(cells::find(lf).at(0).output, Output::Ours);
    EXPECT_FALSE(cells::write(lf, cells::find(lf)[0], BODY));
}

TEST(MdCells, cellsWithoutTextBetween) {
    std::string text = "```calc\nF = 1\n```\n```calc\nA = 2\n```\n```js\n1\n```\n";
    ASSERT_EQ(cells::find(text).size(), 3U);
    text = written(text, "$$\n1\n$$", 0);
    text = written(text, "$$\n2\n$$", 1);
    text = written(text, "three", 2);
    const auto all = cells::find(text);
    ASSERT_EQ(all.size(), 3U) << text;
    EXPECT_EQ(all[0].body, "$$\n1\n$$");
    EXPECT_EQ(all[1].body, "$$\n2\n$$");
    EXPECT_EQ(all[2].body, "three");
}

TEST(MdCells, changedByHandIsNotTouched) {
    const std::string good = written("a\n\n```calc\nF = 12\n```\n\nb\n");
    const auto change = [&](const std::string& what, const std::string& with) {
        std::string s = good;
        const size_t at = s.find(what);
        EXPECT_NE(at, std::string::npos) << what;
        return s.replace(at, what.size(), with);
    };
    const std::string sum = cells::checksum(BODY);
    for (const std::string& text: std::vector<std::string>{
                 change("F = 12\n$$", "F = 12\n$$ (my note)"),            // text of the user's in it
                 change("$$\nF = 12\n$$", "$$\nF = 12\n$$\n\nMy words.\n"),
                 change("$$\nF = 12\n$$", "My words."),
                 change("<!-- /xqt:result -->", ""),                      // its end is lost
                 change("<!-- /xqt:result -->", "<!-- /xqt:resul -->"),
                 change("<!-- /xqt:result -->", "x <!-- /xqt:result -->"),
                 change("<!-- /xqt:result -->", "```\n<!-- /xqt:result -->"),  // …inside a fence of the user's
                 change(sum, "0123456789ab"),                             // its beginning is damaged
                 change(sum, "1234"),
                 change("xqt:result " + sum + " -->", "xqt:result " + sum + " and more -->"),
                 change("xqt:result " + sum, "xqt:result " + sum + " ran=12"),
         }) {
        const auto all = cells::find(text);
        ASSERT_EQ(all.size(), 1U) << text;
        EXPECT_EQ(all[0].output, Output::Changed) << text;
        EXPECT_FALSE(cells::write(text, all[0], "$$\nnew\n$$")) << text;
        EXPECT_FALSE(cells::write(text, all[0], "")) << text;
    }
    // The beginning is gone: what is left is text like any other, a new output goes above it
    const std::string rest = change("<!-- xqt:result " + sum + " -->\n", "");
    ASSERT_EQ(cells::find(rest).at(0).output, Output::None);
    const std::string again = written(rest, "$$\nnew\n$$");
    EXPECT_NE(again.find("F = 12\n$$"), std::string::npos);
    EXPECT_EQ(cells::find(again).at(0).body, "$$\nnew\n$$");
}

TEST(MdCells, anEndThatIsLostTakesNoOtherOutput) {
    std::string text = written(written("```calc\nF = 1\n```\n\nMine.\n\n```calc\nA = 2\n```\n\nMine too.\n", "$$\n1\n$$", 0), "$$\n2\n$$", 1);
    const size_t at = text.find("<!-- /xqt:result -->");
    text.erase(at, 20);
    const auto all = cells::find(text);
    ASSERT_EQ(all.size(), 2U);
    EXPECT_EQ(all[0].output, Output::Changed);
    EXPECT_FALSE(all[0].ended);
    EXPECT_EQ(all[1].output, Output::Ours);
}

TEST(MdCells, textBetweenACellAndItsOutput) {
    // Written there by the user: the output stays where it is, and stays the cell's
    std::string text = written("```calc\nF = 12\n```\n\nb\n");
    text.replace(text.find("```\n\n<!--"), 5, "```\n\nMine.\n\n");
    const std::string other = written(text, "$$\nF = 13\n$$");
    EXPECT_NE(other.find("```\n\nMine.\n\n<!-- xqt:result"), std::string::npos) << other;
    EXPECT_EQ(other.find("F = 12\n$$"), std::string::npos);
    const std::string none = written(text, "");
    EXPECT_NE(none.find("Mine.\n"), std::string::npos);
    EXPECT_EQ(none.find("xqt:"), std::string::npos);
}

TEST(MdCells, commentsInOtherPlacesAreNoOutput) {
    const std::string output = written("```calc\nF = 12\n```");
    const std::string mark = output.substr(output.find("<!--"));
    // In a code block between the cell and the next, in a quote, without a cell above it
    for (const std::string& text: std::vector<std::string>{"```calc\nF = 1\n```\n\n````\n" + mark + "\n````\n", "```calc\nF = 1\n```\n\n> " + mark.substr(0, mark.find('\n')) + "\n"}) {
        EXPECT_EQ(cells::find(text).at(0).output, Output::None) << text;
        EXPECT_NE(written(text, "x").find(text.substr(text.find("```\n\n") + 4)), std::string::npos) << written(text, "x");
    }
    EXPECT_TRUE(cells::find(mark).empty());
    // A second one below the same cell (the cell between was deleted): only the first is its own
    const std::string two = output + "\n\n" + mark + "\n";
    const std::string after = written(two, "$$\nnew\n$$");
    EXPECT_NE(after.find(mark), std::string::npos);
}

TEST(MdCells, releasedItIsTextOfTheUsers) {
    std::string text = written("```calc\nF = 12\n```\n\nb\n");
    text.replace(text.find("F = 12\n$$"), 6, "F = 99");
    const auto changed = cells::find(text);
    ASSERT_EQ(changed.at(0).output, Output::Changed);
    const std::string free = applied(text, cells::release(text, changed[0]));
    EXPECT_EQ(free, "```calc\nF = 12\n```\n\n\n$$\nF = 99\n$$\n\n\nb\n");
    const std::string again = written(free);
    EXPECT_NE(again.find("F = 99"), std::string::npos);
    EXPECT_EQ(cells::find(again).at(0).output, Output::Ours);
}

TEST(MdCells, saysOfWhatCodeItIs) {
    const std::string text = "```js\nlog(1)\n```\n";
    const std::string sum = cells::checksum("log(1)\n");
    const auto change = cells::write(text, cells::find(text).at(0), "1", sum);
    ASSERT_TRUE(change);
    const std::string after = applied(text, {*change});
    EXPECT_EQ(cells::find(after).at(0).ranAs, sum);
    EXPECT_EQ(cells::find(after)[0].output, Output::Ours);
    EXPECT_FALSE(cells::write(after, cells::find(after)[0], "1", sum));
    EXPECT_TRUE(cells::write(after, cells::find(after)[0], "1", cells::checksum("log(2)")));  // (the same from other code)
}

TEST(MdCells, checksumsIgnoreWhatEditorsChange) {
    EXPECT_EQ(cells::checksum("a\nb"), cells::checksum("\n\na  \r\nb\r\n\n"));
    EXPECT_NE(cells::checksum("a\nb"), cells::checksum("a\n\nb"));
    EXPECT_NE(cells::checksum("a\nb"), cells::checksum("a\n b"));
    EXPECT_EQ(cells::checksum("a").size(), 12U);
}

/// Whatever is done to a text with outputs, writing and removing them keeps every word that is not between two good comments.
TEST(MdCells, randomDamageNeverCostsWords) {
    std::mt19937 random(7);
    const std::string clean = "one\n\n```calc\nF = 1\n```\n\ntwo\n\n```calc\nA = 2\n```\nthree\n\n```js\n1\n```\n\nfour";
    std::string good = clean;
    for (size_t i = 0; i < 3; ++i) {
        good = written(good, "$$\nres" + std::to_string(i) + "\n$$", i);
    }
    ASSERT_EQ(cells::find(good).size(), 3U);
    for (int round = 0; round < 3000; ++round) {
        std::string text = good;
        for (int n = 1 + static_cast<int>(random() % 3); n > 0; --n) {
            const size_t at = random() % (text.size() + 1);
            if (random() % 2) {
                text.insert(at, random() % 3 ? " MINE " : "\n\nMINE\n\n");
            } else {
                text.erase(at, random() % 12);
            }
        }
        const auto count = [](const std::string& s) {
            size_t n = 0;
            for (size_t at = 0; (at = s.find("MINE", at)) != std::string::npos; at += 4) {
                ++n;
            }
            return n;
        };
        for (const std::string body: {"$$\nnew\n$$", ""}) {
            EditSet all;
            for (const Cell& c: cells::find(text)) {
                // (what is replaced is what the app wrote, to the letter)
                if (const auto change = cells::write(text, c, body)) {
                    if (c.output == Output::Ours) {
                        ASSERT_TRUE(c.body.starts_with("$$\nres")) << text;
                    }
                    all.push_back(*change);
                }
            }
            ASSERT_EQ(count(applied(text, all)), count(text)) << text;
        }
    }
}

/// What js cells give for print('') or empty cells of a table: still found as the app's, and not once more below at the next run
TEST(MdCells, outputsWithEmptyBlocks) {
    for (const std::string body: {"```\n\n```", "|  |\n| --- |\n\n```\n\n```", "| a |\n| --- |\n|  |\n|  |\n\n```\n\n```\n\n```\n\n\n```", "|  |  |\n| ---: | --- |\n| 1 |  |\n\n```\nx\n```"}) {
        for (const std::string below: {"", "\ntext\n", "---\n"}) {
            const std::string text = written("```js\nprint('')\n```\n" + below, body);
            const auto all = cells::find(text);
            ASSERT_EQ(all.size(), 1U);
            EXPECT_EQ(all[0].output, Output::Ours) << text;
            EXPECT_EQ(all[0].body, body);
        }
    }
}

TEST(MdCells, insertsLines) {
    // `|`: the cursor before and after
    const auto put = [](std::string text, const std::vector<std::string>& lines = {"a = 1", "b = 2"}) {
        const size_t at = text.find('|');
        text.erase(at, 1);
        const auto e = cells::insertLines(text, at, lines);
        text.replace(e.from, e.to - e.from, e.with);
        return text.insert(e.caret, "|");
    };
    EXPECT_EQ(put("```calc\nF = |1\nG = 2\n```\n"), "```calc\nF = 1\na = 1\nb = 2|\nG = 2\n```\n");
    EXPECT_EQ(put("```calc\n|\n```\n"), "```calc\na = 1\nb = 2|\n```\n");
    EXPECT_EQ(put("```calc\n|```\n"), "```calc\na = 1\nb = 2|\n```\n");
    EXPECT_EQ(put("```c|alc\nF = 1\n```"), "```calc\na = 1\nb = 2|\nF = 1\n```");
    EXPECT_EQ(put("```calc\nF = 1\n```|"), "```calc\nF = 1\na = 1\nb = 2|\n```");
    EXPECT_EQ(put("|"), "```calc\na = 1\nb = 2|\n```");
    EXPECT_EQ(put("One\ntwo| three\nfour\n\nnext"), "One\ntwo three\nfour\n\n```calc\na = 1\nb = 2|\n```\n\nnext");
    EXPECT_EQ(put("One\n\n|\n\nnext"), "One\n\n```calc\na = 1\nb = 2|\n```\n\nnext");
    EXPECT_EQ(put("One\n|"), "One\n\n```calc\na = 1\nb = 2|\n```");
    EXPECT_EQ(put("- a|\n- b\n"), "- a\n- b\n\n```calc\na = 1\nb = 2|\n```\n");
    EXPECT_EQ(put("```js\n1|\n```\n"), "```js\n1\n```\n\n```calc\na = 1\nb = 2|\n```\n");
    // In an output: below it, which stays the app's
    std::string text = written("```calc\nF = 12\n```\n\nb\n");
    text.insert(text.find("F = 12\n$$") + 2, "|");
    text = put(text);
    EXPECT_NE(text.find("<!-- /xqt:result -->\n\n```calc\na = 1\nb = 2|\n```\n\nb\n"), std::string::npos) << text;
    text.erase(text.find('|'), 1);
    ASSERT_EQ(cells::find(text).size(), 2U);
    EXPECT_EQ(cells::find(text)[0].output, Output::Ours);
}

TEST(MdCells, whichCellAndLine) {
    const std::string text = "x\n\n```calc\na\nb\n```\n\ny";
    const auto all = cells::find(text);
    EXPECT_FALSE(cells::at(all, 0));
    EXPECT_EQ(cells::at(all, all[0].begin), 0U);
    EXPECT_EQ(cells::at(all, all[0].end), 0U);
    EXPECT_FALSE(cells::at(all, text.size()));
    EXPECT_EQ(cells::lineOf(text, all[0], all[0].begin), 0);
    EXPECT_EQ(cells::lineOf(text, all[0], text.find("b\n")), 1);
    EXPECT_EQ(cells::lineOf(text, all[0], all[0].end), 1);
}

// --- changes together with an edit ------------------------------------------------------------------------------------------

TEST(MdEditSet, undoneAndComposed) {
    const std::string text = "one two three";
    const EditSet a{{0, "one", "1"}, {8, "three", "3!"}};
    EXPECT_EQ(applied(text, a), "1 two 3!");
    EXPECT_EQ(applied("1 two 3!", inverse(a)), text);
    const EditSet b{{1, "", "x"}, {6, "3!", ""}};
    EXPECT_EQ(applied(text, composed(a, b)), "1x two ");
    // A letter more at the end of what was typed is one replacement
    const EditSet typed = composed({{3, "", "a"}}, {{4, "", "b"}});
    EXPECT_EQ(typed, (EditSet{{3, "", "ab"}}));
    EXPECT_TRUE(composed(a, inverse(a)).empty());
}

TEST(MdEditSet, placesMove) {
    const EditSet a{{2, "bb", "x"}, {6, "", "yyy"}};
    EXPECT_EQ(movedBy(a, 0), 0U);
    EXPECT_EQ(movedBy(a, 2), 2U);
    EXPECT_EQ(movedBy(a, 3), 3U);
    EXPECT_EQ(movedBy(a, 5), 4U);
    EXPECT_EQ(movedBy(a, 6), 5U);  // (what is inserted there comes behind it)
    EXPECT_EQ(movedBy(a, 7), 9U);
}

TEST(MdEditSet, randomCompositions) {
    std::mt19937 random(3);
    const auto some = [&](const std::string& text) {
        EditSet out;
        for (size_t at = random() % 4; at <= text.size(); at += 1 + random() % 5) {
            const size_t length = std::min<size_t>(random() % 4, text.size() - at);
            out.push_back({at, text.substr(at, length), std::string(random() % 4, static_cast<char>('A' + random() % 26))});
            at += length;
        }
        return out;
    };
    for (int round = 0; round < 5000; ++round) {
        std::string text;
        for (size_t i = random() % 20; i > 0; --i) {
            text += static_cast<char>('a' + random() % 26);
        }
        const EditSet a = some(text);
        const std::string between = applied(text, a);
        const EditSet b = some(between);
        const std::string after = applied(between, b);
        ASSERT_EQ(applied(text, composed(a, b)), after);
        ASSERT_EQ(applied(after, inverse(composed(a, b))), text);
    }
}

// --- `js` cells: is an output of the code there is now? -----------------------------------------------------------------------------

TEST(MdCellsJs, anOutputIsOldWhenItsCodeOrWhatItUsesChanged) {
    const auto sumOf = [](const std::string& t, size_t i) { return cells::sourceSum(cells::find(t), i); };
    const std::string text = "```calc\nF = 1\ng(x) = x\n```\n\n```js\nlet a = 1\n```\n\n```js\nprint(a)\n```\n\n```js\nprint(F)\n```\n";
    const auto changed = [&](const std::string& from, const std::string& to) {
        std::string t = text;
        return t.replace(t.find(from), from.size(), to);
    };
    EXPECT_NE(sumOf(text, 2), sumOf(changed("a = 1", "a = 2"), 2)) << "a cell before it";
    EXPECT_EQ(sumOf(text, 1), sumOf(changed("print(a)", "print(b)"), 1)) << "one after it does not count";
    EXPECT_EQ(sumOf(text, 2), sumOf(changed("F = 1", "F = 2"), 2)) << "a value it does not use";
    EXPECT_NE(sumOf(text, 3), sumOf(changed("F = 1", "F = 2"), 3));

    std::string t = text;
    auto all = cells::find(t);
    const auto edit = cells::write(t, all[2], "```\n1\n```", cells::sourceSum(all, 2));
    ASSERT_TRUE(edit);
    t.replace(edit->at, edit->removed.size(), edit->inserted);
    all = cells::find(t);
    ASSERT_EQ(all[2].output, cells::Cell::Output::Ours);
    EXPECT_FALSE(cells::outdated(all, 2));
    EXPECT_FALSE(cells::outdated(all, 1)) << "it has none";
    t.replace(t.find("a = 1"), 5, "a = 3");
    EXPECT_TRUE(cells::outdated(cells::find(t), 2));
}

TEST(MdCells, textsInReadingOrder) {
    using cells::Spot;
    EXPECT_TRUE(cells::readingOrder({}).empty());
    EXPECT_EQ(cells::readingOrder({{1, 0, 0}, {0, 50, 300}, {0, 50, 100}}), (std::vector<size_t>{2, 1, 0})) << "by page, then from the top";
    EXPECT_EQ(cells::readingOrder({{0, 300, 98}, {0, 50, 100}, {0, 10, 120}}), (std::vector<size_t>{1, 0, 2})) << "beside each other, though not placed to the point";
    EXPECT_EQ(cells::readingOrder({{0, 300, 90}, {0, 50, 100}}), (std::vector<size_t>{0, 1}));
    EXPECT_EQ(cells::readingOrder({{0, 5, 5}, {0, 5, 5}}), (std::vector<size_t>{0, 1}));
}

TEST(MdCellsTest, decimalsAreALineOfTheText) {
    const auto set = [](const std::string& text, const std::string& at, int n) {
        const auto e = xqt::md::cells::setDigits(text, text.find(at), n);
        return e ? xqt::md::applied(text, {*e}) : std::string("nothing");
    };
    const std::string two = "```calc\na = 1\n```\n\n```calc\nb = 2\n```\n";
    EXPECT_EQ(set(two, "b = 2", 3), "```calc\ndigits(3)\na = 1\n```\n\n```calc\nb = 2\n```\n") << "for all of them";
    const std::string own = "```calc\ndigits(3)\n```\n\n```calc\n digits( 4 ) # here\nb = 2\n```\n";
    EXPECT_EQ(set(own, "b = 2", 5), "```calc\ndigits(3)\n```\n\n```calc\n digits(5) # here\nb = 2\n```\n") << "the last one above";
    EXPECT_EQ(set(own, "digits(3)", 1), "```calc\ndigits(1)\n```\n\n```calc\n digits( 4 ) # here\nb = 2\n```\n");
    EXPECT_EQ(set(own, "digits(3)", 3), "nothing");
    EXPECT_EQ(set("```js\nprint(1)\n```\n", "print", 3), "nothing");

    const auto cells = xqt::md::cells::find(own);
    ASSERT_EQ(cells.size(), 2U);
    EXPECT_EQ(xqt::md::cells::digitsOf(cells, 0), 3);
    EXPECT_EQ(xqt::md::cells::digitsOf(cells, 1), 4);
    EXPECT_FALSE(xqt::md::cells::digitsOf(xqt::md::cells::find(two), 1));
}

TEST(MdCellsTest, decimalsDoNotMakeAScriptOld) {
    const auto sum = [](const std::string& calc) {
        return xqt::md::cells::sourceSum(xqt::md::cells::find("```calc\n" + calc + "```\n\n```js\nprint(F)\n```\n"), 1);
    };
    EXPECT_EQ(sum("F = 2\n"), sum("digits(4)\nF = 2\n"));
    EXPECT_NE(sum("F = 2\n"), sum("digits(4)\nF = 3\n"));
}
