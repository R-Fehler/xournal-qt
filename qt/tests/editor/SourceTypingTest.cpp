// What typing does beyond the letters (SourceTyping.h): lists, pairs, addresses, counting.
#include <gtest/gtest.h>

#include "MarkedText.h"
#include "editor/SourceLanguage.h"
#include "editor/SourceTyping.h"

using namespace xqt;

namespace {
struct SourceTypingTest: ::testing::Test, test::MarkedText {
    SourceLanguage plain;
    QString run(const char* command, const QString& text) {
        const source::Selection s = set(text);
        return shown(plain.run(command, doc, s).value_or(s));
    }
    QString typed(QChar sign, const QString& text, const source::Pairs& pairs = {"([{", ")]}", "\"$", "*"}) {
        const source::Selection s = set(text);
        const auto now = sign == u'\b' ? source::erasePair(doc, s, pairs) : source::typePaired(doc, s, sign, pairs);
        return now ? shown(*now) : QStringLiteral("as it is");
    }
};
}  // namespace

TEST_F(SourceTypingTest, enterKeepsTheIndentAndGoesOnWithAList) {
    EXPECT_EQ(shown(source::newLine(doc, set("  text|"))), "  text\n  |");
    EXPECT_EQ(shown(source::newLine(doc, set("- item|"))), "- item\n- |");
    EXPECT_EQ(shown(source::newLine(doc, set("- item\n- |"))), "- item\n|");
    EXPECT_EQ(shown(source::newLine(doc, set("#table(|"))), "#table(\n  |");
}

TEST_F(SourceTypingTest, enterCountsOn) {
    EXPECT_EQ(run("newLine", "1. one|\n2. two\n\n3. three\nText\n1. other"),
              "1. one\n2. |\n3. two\n\n4. three\nText\n1. other");
    doc.undo();  // (one step)
    EXPECT_EQ(doc.toPlainText(), "1. one\n2. two\n\n3. three\nText\n1. other");
    EXPECT_EQ(run("newLine", "9) nine|"), "9) nine\n10) |");
    EXPECT_EQ(run("newLine", "1. one\n   - in it|\n2. two"), "1. one\n   - in it\n   - |\n2. two");
    EXPECT_EQ(run("newLine", "1. a\n1. b|\n1. c"), "1. a\n1. b\n1. |\n1. c") << "all the same: so they stay";
    EXPECT_EQ(run("newLine", "2026. A year|"), "2026. A year\n2027. |");
}

TEST_F(SourceTypingTest, anEmptyItemGoesOutOrEndsTheList) {
    EXPECT_EQ(run("newLine", "1. one\n   - in it\n   - |\n2. two"), "1. one\n   - in it\n2. |\n3. two");
    EXPECT_EQ(run("newLine", "- one\n- |"), "- one\n|");
}

TEST_F(SourceTypingTest, tabMakesAnItemOneOfTheItemAbove) {
    EXPECT_EQ(run("indent", "1. one\n2. |two\n3. three"), "1. one\n   1. |two\n2. three");
    EXPECT_EQ(run("unindent", "1. one\n   1. tw|o\n2. three"), "1. one\n2. tw|o\n3. three");
    EXPECT_EQ(run("indent", "- one\n- |"), "- one\n  - |");
    EXPECT_EQ(run("indent", "- |one"), "- |one") << "the first one is of nothing";
    EXPECT_EQ(run("indent", "- one\n- tw|o"), "- one\n- tw  |o") << "in its text: spaces";
    EXPECT_EQ(run("indent", "- one\n<- two\n- three|"), "- one\n  <- two\n  - three|");
}

TEST_F(SourceTypingTest, itemsMovedAndDeletedAreCountedAgain) {
    EXPECT_EQ(run("moveLineUp", "1. one\n2. tw|o\n3. three"), "1. tw|o\n2. one\n3. three");
    EXPECT_EQ(run("moveLineDown", "1. o|ne\n2. two\n3. three"), "1. two\n2. o|ne\n3. three");
    EXPECT_EQ(run("deleteLine", "1. one\n2. t|wo\n3. three\n4. four"), "1. one\n2. t|hree\n3. four");
    EXPECT_EQ(run("moveLineDown", "o|ne\ntwo"), "two\no|ne");
}

TEST_F(SourceTypingTest, bracketsAndQuotesComeInPairs) {
    EXPECT_EQ(typed(u'(', "f|"), "f(|)");
    EXPECT_EQ(typed(u'(', "|word"), "as it is") << "before a word";
    EXPECT_EQ(typed(u')', "f(a|)"), "f(a)|");
    EXPECT_EQ(typed(u')', "((a|)"), "as it is") << "one is missing";
    EXPECT_EQ(typed(u'"', "say |"), "say \"|\"");
    EXPECT_EQ(typed(u'"', "say \"hi|\""), "say \"hi\"|");
    EXPECT_EQ(typed(u'"', "5|"), "as it is") << "inches";
    EXPECT_EQ(typed(u'"', "say \"hi|"), "as it is") << "the end of it";
    EXPECT_EQ(typed(u'$', "costs \\|"), "as it is") << "escaped";
    EXPECT_EQ(typed(u'x', "|"), "as it is");
    EXPECT_EQ(typed(u'\b', "f(|)"), "f|");
    EXPECT_EQ(typed(u'\b', "f(a|)"), "as it is");
}

TEST_F(SourceTypingTest, pairsGoAroundTheSelection) {
    EXPECT_EQ(typed(u'(', "a <word| b"), "a (<word|) b");
    EXPECT_EQ(typed(u'*', "a |word< b"), "a *|word<* b");
    EXPECT_EQ(typed(u'*', "a |"), "as it is") << "only around a selection";
    EXPECT_EQ(typed(u'x', "<word|"), "as it is") << "in its place";
}

TEST_F(SourceTypingTest, addressesAndCounts) {
    EXPECT_TRUE(source::isAddress("https://example.org/a?b=c"));
    EXPECT_FALSE(source::isAddress("see https://example.org"));
    EXPECT_FALSE(source::isAddress("word"));
    const source::Counts n = source::count("= A title\n\n- don't, 3 times…\n");
    EXPECT_EQ(n.words, 5);
    EXPECT_EQ(n.characters, 26);
}
