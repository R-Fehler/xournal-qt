// In what two texts differ (qt/docs/features/text-changes.md)
#include <gtest/gtest.h>

#include "editor/TextDiff.h"

using namespace xqt;
using diff::Hunk;

namespace {
/// The marked words of a text, in brackets
QString marked(QString text, const std::vector<diff::Range>& marks) {
    for (auto m = marks.rbegin(); m != marks.rend(); ++m) {
        text.insert(m->start + m->length, u']');
        text.insert(m->start, u'[');
    }
    return text;
}
std::pair<std::string, std::string> wordsOf(const char* before, const char* after) {
    const QString a = QString::fromUtf8(before), b = QString::fromUtf8(after);
    const diff::Words w = diff::words(a, b);
    return {marked(a, w.before).toStdString(), marked(b, w.after).toStdString()};
}
using Two = std::pair<std::string, std::string>;
using Rows = std::vector<std::pair<int, int>>;
}  // namespace

TEST(TextDiff, linesThatWereChangedAddedAndRemoved) {
    EXPECT_TRUE(diff::lines("a\nb\n", "a\nb\n").empty());
    EXPECT_TRUE(diff::lines("", "").empty());
    EXPECT_EQ(diff::lines("a\nb\nc\n", "a\nB\nc\n"), (std::vector<Hunk>{{1, 1, 1, 1}}));
    EXPECT_EQ(diff::lines("a\nc\n", "a\nb\nc\n"), (std::vector<Hunk>{{1, 0, 1, 1}}));
    EXPECT_EQ(diff::lines("a\nb\nc\n", "a\nc\n"), (std::vector<Hunk>{{1, 1, 1, 0}}));
    EXPECT_EQ(diff::lines("a\nb\nc\nd\ne\n", "A\nb\nc\nd\nE\n"), (std::vector<Hunk>{{0, 1, 0, 1}, {4, 1, 4, 1}}));
}

TEST(TextDiff, theEndOfTheTextIsALineLikeTheOthers) {
    // (as the editor shows it: "a\n" has an empty second line)
    EXPECT_EQ(diff::lines("a", "a\n"), (std::vector<Hunk>{{1, 0, 1, 1}}));
    EXPECT_EQ(diff::lines("a\n", "a"), (std::vector<Hunk>{{1, 1, 1, 0}}));
    EXPECT_EQ(diff::lines("", "a"), (std::vector<Hunk>{{0, 1, 0, 1}}));
    EXPECT_EQ(diff::lines("a\nb", "a\nc"), (std::vector<Hunk>{{1, 1, 1, 1}}));
}

TEST(TextDiff, aNewFunctionIsWholeNotCutAtItsBrackets) {
    const char* before = "f() {\n    one\n}\n\ng() {\n    two\n}\n";
    const char* after = "f() {\n    one\n}\n\nh() {\n    new\n}\n\ng() {\n    two\n}\n";
    EXPECT_EQ(diff::lines(before, after), (std::vector<Hunk>{{4, 0, 4, 4}}));
}

TEST(TextDiff, theWordsThatDifferInALine) {
    EXPECT_EQ(wordsOf("The quick brown fox jumps", "The quick red fox jumps"), (Two{"The quick [brown] fox jumps", "The quick [red] fox jumps"}));
    EXPECT_EQ(wordsOf("one two three four", "one two and three four"), (Two{"one two three four", "one two [and] three four"}));
    EXPECT_EQ(wordsOf("f(a, b) + 10", "f(a, c) + 10"), (Two{"f(a, [b]) + 10", "f(a, [c]) + 10"}));
    // two words next to each other are one mark
    EXPECT_EQ(wordsOf("we go by slow train to the far north", "we go by fast ship to the far north"),
              (Two{"we go by [slow train] to the far north", "we go by [fast ship] to the far north"}));
    EXPECT_EQ(wordsOf("Größe und Maß der Dinge", "Größe und Zahl der Dinge"), (Two{"Größe und [Maß] der Dinge", "Größe und [Zahl] der Dinge"}));
    EXPECT_EQ(wordsOf("今天天气很好", "今天天气不好"), (Two{"今天天气[很]好", "今天天气[不]好"}));
    EXPECT_EQ(wordsOf("so good 👍 it is", "so good 🎉 it is"), (Two{"so good [👍] it is", "so good [🎉] it is"}));
}

TEST(TextDiff, aLineThatIsAnotherOneHasNoMarks) {
    EXPECT_EQ(wordsOf("alpha beta gamma", "nothing of the kind"), (Two{"alpha beta gamma", "nothing of the kind"}));
    EXPECT_EQ(wordsOf("", "new"), (Two{"", "new"}));
}

TEST(TextDiff, aParagraphThatOnlyRunsDifferentlyHasOnlyItsNewWordsMarked) {
    EXPECT_EQ(wordsOf("one two three four\nfive six seven eight", "one two and three\nfour five six seven\neight"),
              (Two{"one two three four\nfive six seven eight", "one two [and] three\nfour five six seven\neight"}));
}

TEST(TextDiff, spacesAtTheBeginOfALineAreMarked) {
    EXPECT_EQ(wordsOf("  return x + y", "    return x + y"), (Two{"[  ]return x + y", "[    ]return x + y"}));
}

TEST(TextDiff, aLineBeforeAnotherHasItsOwnIndentation) {
    EXPECT_EQ(wordsOf("    y = z - H(x) + more of it", "    # what is new\n    y = z - h(x) + more of it"),
              (Two{"    y = z - [H](x) + more of it", "    # what is new\n    y = z - [h](x) + more of it"}));
}

TEST(TextDiff, linesThatAreAlikeStandBesideEachOther) {
    EXPECT_EQ(diff::beside({"a b c"}, {"a b d"}), (Rows{{0, 0}}));
    EXPECT_EQ(diff::beside({}, {"x", "y"}), (Rows{{-1, 0}, {-1, 1}}));
    EXPECT_EQ(diff::beside({"x", "y"}, {}), (Rows{{0, -1}, {1, -1}}));
    // the changed line is found behind the new ones
    EXPECT_EQ(diff::beside({"the sum of all parts"}, {"first", "second", "the sum of some parts"}), (Rows{{-1, 0}, {-1, 1}, {0, 2}}));
    EXPECT_EQ(diff::beside({"removed here", "the sum of all parts", "gone"}, {"the sum of some parts"}), (Rows{{0, -1}, {1, 0}, {2, -1}}));
    // unlike ones fill the rows
    EXPECT_EQ(diff::beside({"alpha", "beta"}, {"one", "two", "three"}), (Rows{{0, 0}, {1, 1}, {-1, 2}}));
}
