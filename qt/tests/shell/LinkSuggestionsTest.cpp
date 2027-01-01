/*
 * xournal-qt: the documents offered after "[[" (qt/docs/features/links.md, "Typing a link"), the aliases of notes in the
 * index, and the note a link to nowhere makes.
 *
 * @license GNU GPLv2 or later
 */
#include <QTemporaryDir>
#include <gtest/gtest.h>

#include "session/DocumentLink.h"
#include "session/Tags.h"
#include "shell/DocumentFiles.h"
#include "shell/DocumentLinks.h"
#include "shell/LibraryIndex.h"
#include "shell/LinkSuggestions.h"
#include "support/TestSupport.h"

using namespace xqt;
using xqt::test::writeFile;

namespace {
class LinkSuggestionsTest: public ::testing::Test {
protected:
    void SetUp() override {
        root = fs::path(tmp.path().toStdString()) / "Library";
        writeFile(root / "Courses" / "start.md", "x");
        writeFile(root / "Courses" / "Kalman filter.md", "---\naliases: [KF, State estimator]\n---\n# K\n");
        writeFile(root / "Archive" / "Old kalman.md", "x");
        writeFile(root / "Archive" / "Plan.md", "x");
        writeFile(root / "Plan.md", "x");
        writeFile(root / "Skalman.md", "x");
    }
    std::vector<std::string> texts(const std::string& typed, bool embed = false, bool inTable = false) {
        LibraryIndex index(root);
        index.update(DocumentFiles::scanRecursive(root));
        index.waitForDone();
        std::vector<std::string> out;
        for (const LinkSuggestion& s: LinkSuggestions::find(index, {typed, embed, inTable}, root / "Courses" / "start.md")) {
            out.push_back(s.text);
        }
        return out;
    }
    QTemporaryDir tmp;
    fs::path root;
};
using Texts = std::vector<std::string>;
}  // namespace

TEST_F(LinkSuggestionsTest, outsideAVaultTheyAreWrittenAsPaths) {
    EXPECT_EQ(texts("KALMAN"), (Texts{"[Kalman filter](Kalman%20filter.md)", "[Old kalman](../Archive/Old%20kalman.md)",
                                      "[Skalman](../Skalman.md)"}))
            << "a name that begins so, a word that does, a name with it";
    EXPECT_EQ(texts("state"), Texts{"[State estimator](Kalman%20filter.md)"}) << "by another name";
    EXPECT_EQ(texts("kalman f", true), Texts{"[[Kalman filter]]"}) << "after ![[";
    EXPECT_TRUE(texts("nothing").empty());
    EXPECT_EQ(texts("").size(), 5u) << "all but the document itself";
    EXPECT_EQ(texts("").front(), "[Kalman filter](Kalman%20filter.md)") << "the closest first";
}

TEST_F(LinkSuggestionsTest, inAVaultTheyAreWrittenAsObsidianDoes) {
    writeFile(root / ".obsidian" / "app.json", "{}");
    EXPECT_EQ(texts("kalman f"), Texts{"[[Kalman filter]]"});
    EXPECT_EQ(texts("kf"), Texts{"[[Kalman filter|KF]]"});
    EXPECT_EQ(texts("kf", false, true), Texts{"[[Kalman filter\\|KF]]"});
    EXPECT_EQ(texts("plan"), (Texts{"[[Plan]]", "[[Archive/Plan]]"})) << "two have the name";
    writeFile(root / ".obsidian" / "app.json", R"({"useMarkdownLinks": true})");
    EXPECT_EQ(texts("kalman f"), Texts{"[Kalman filter](Kalman%20filter.md)"});
}

TEST_F(LinkSuggestionsTest, aliasesAreKeptInTheIndexAndFoundByTheSearch) {
    const QStringList both{"KF", "State estimator"};
    EXPECT_EQ(tags::aliasesOf("---\naliases:\n  - KF\n  - \"State estimator\"\n---\n"), both);
    EXPECT_EQ(tags::aliasesOf("---\nalias: State estimator\n---\n"), QStringList{"State estimator"});
    EXPECT_TRUE(tags::aliasesOf("aliases: [a]\n").isEmpty());
    {
        LibraryIndex index(root);
        index.update(DocumentFiles::scanRecursive(root));
        index.waitForDone();
        index.flush();
    }
    LibraryIndex again(root);
    again.update(DocumentFiles::scanRecursive(root));
    again.waitForDone();
    EXPECT_EQ(again.documentsRead(), 0);
    const auto hits = again.search("state est");
    ASSERT_EQ(hits.size(), 1u);
    EXPECT_EQ(hits[0].file, root / "Courses" / "Kalman filter.md");
    EXPECT_TRUE(hits[0].inName);
}

TEST_F(LinkSuggestionsTest, aNoteIsMadeWhereItsLinkSays) {
    const fs::path from = root / "Courses" / "start.md";
    const auto made = [&](const char* target) {
        const auto link = QString::fromUtf8(target).startsWith("[[") ? links::parseWiki(QString::fromUtf8(target).mid(2).chopped(2))
                                                                     : links::parse(QString::fromUtf8(target));
        return link ? DocumentLinks::newNoteFor(*link, from, root) : fs::path();
    };
    EXPECT_EQ(made("New%20idea.md#a"), root / "Courses" / "New idea.md");
    EXPECT_EQ(made("../Ideas/New.md"), root / "Ideas" / "New.md");
    EXPECT_EQ(made("../../outside.md"), fs::path());
    EXPECT_EQ(made("new.pdf"), fs::path());
    EXPECT_EQ(made("[[New v1.2]]"), root / "Courses" / "New v1.2.md");
    EXPECT_EQ(made("[[new.pdf]]"), fs::path());
    writeFile(root / ".obsidian" / "app.json", R"({"newFileLocation": "folder", "newFileFolderPath": "Inbox"})");
    EXPECT_EQ(made("[[New]]"), root / "Inbox" / "New.md");
    EXPECT_EQ(made("[[Ideas/New]]"), root / "Ideas" / "New.md");
    EXPECT_EQ(made("[[../../New]]"), fs::path());
}
