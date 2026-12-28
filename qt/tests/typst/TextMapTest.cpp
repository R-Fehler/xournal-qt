#include <gtest/gtest.h>

#include "typst/TextMap.h"

using xqt::typst::TextMap;

namespace {
/// Where the place marked "|" in `before` is in `after`, marked there
QString mapped(QString before, const QString& after) {
    const qsizetype at = before.indexOf(u'|');
    before.remove(at, 1);
    const TextMap map(before, after);
    QString out = after;
    return out.insert(map.toAfter(at), u'|');
}
}  // namespace

TEST(TextMap, aPlaceStaysWithItsLineWhenLinesComeAndGo) {
    EXPECT_EQ(mapped("one\ntw|o\nthree\n", "zero\none\ntwo\nthree\n"), "zero\none\ntw|o\nthree\n");
    EXPECT_EQ(mapped("one\ntwo\nthr|ee\n", "one\nthree\n"), "one\nthr|ee\n");
    EXPECT_EQ(mapped("a\nb\nc\nd|\ne\n", "a\nX\nY\nZ\nc\nd\ne\n"), "a\nX\nY\nZ\nc\nd|\ne\n");
}

TEST(TextMap, inAChangedLineTheSameBeginningOrEndKeepsIt) {
    EXPECT_EQ(mapped("= Intro\nThe first wor|d here.\n", "= Intro\nThe first big word here.\n"),
              "= Intro\nThe first big wor|d here.\n");
    EXPECT_EQ(mapped("x\nThe s|tart\n", "x\nThe start changed\n"), "x\nThe s|tart changed\n");
}

TEST(TextMap, aPlaceInLinesThatWentGoesToWhereTheyWere) {
    EXPECT_EQ(mapped("keep\ngo a|way\nalso\nend\n", "keep\nend\n"), "keep\n|end\n");
}

TEST(TextMap, backwardsToo) {
    const QString before = "a\nb\nc\n", after = "a\nnew\nb\nc\n";
    const TextMap map(before, after);
    EXPECT_EQ(map.toBefore(after.indexOf("c")), before.indexOf("c"));
    EXPECT_EQ(map.toAfter(before.size()), after.size());
    EXPECT_EQ(map.toAfter(0), 0);
}

TEST(TextMap, aLongTextWithManyChangesIsQuick) {
    QString before, after;
    for (int i = 0; i < 20000; ++i) {
        before += QStringLiteral("line %1\n").arg(i);
        after += i % 7 == 0 ? QStringLiteral("changed %1\n").arg(i) : QStringLiteral("line %1\n").arg(i);
    }
    const TextMap map(before, after);
    const qsizetype at = before.indexOf("line 19998");
    EXPECT_EQ(map.toAfter(at), after.indexOf("line 19998"));
}

TEST(TextMap, manyChangesAllOverAThesisChapter) {
    QString before, after;
    for (int i = 0; i < 3000; ++i) {
        before += QStringLiteral("sentence %1 of the chapter\n").arg(i);
        if (i % 10 == 3) {
            after += QStringLiteral("a new sentence before %1\n").arg(i);  // (one more line)
        }
        if (i % 25 != 7) {
            after += QStringLiteral("sentence %1 of the chapter\n").arg(i);  // (some go)
        }
    }
    const TextMap map(before, after);
    for (int i: {0, 3, 1500, 2998}) {
        const QString line = QStringLiteral("sentence %1 of").arg(i);
        EXPECT_EQ(map.toAfter(before.indexOf(line) + 4), after.indexOf(line) + 4) << i;
    }
}
