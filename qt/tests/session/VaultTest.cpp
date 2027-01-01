/*
 * xournal-qt: Obsidian vaults (qt/docs/features/obsidian.md): what a vault's settings say, its files by name, the
 * pictures of a note in one.
 *
 * @license GNU GPLv2 or later
 */
#include <QTemporaryDir>
#include <gtest/gtest.h>

#include "session/DocumentImages.h"
#include "session/Vault.h"
#include "support/TestSupport.h"

using namespace xqt;
using xqt::test::writeFile;

namespace {
fs::path made(const QTemporaryDir& tmp, const std::string& settings) {
    const fs::path root = fs::path(tmp.path().toStdString()) / "vault";
    writeFile(root / ".obsidian" / "app.json", settings);
    writeFile(root / "Notes" / "Sub" / "a.md", "x");
    writeFile(root / "Files" / "figure.png", "png");
    return root;
}
}  // namespace

TEST(VaultTest, aFolderWithObsidiansSettingsIsAVault) {
    QTemporaryDir tmp;
    const fs::path root = made(tmp, "{}");
    writeFile(root.parent_path() / "outside.md", "x");
    ASSERT_TRUE(Vault::of(root / "Notes" / "Sub" / "a.md"));
    EXPECT_EQ(Vault::of(root / "Notes" / "Sub" / "a.md")->root(), root);
    EXPECT_TRUE(Vault::of(root / "new.md"));
    EXPECT_FALSE(Vault::of(root.parent_path() / "outside.md"));
    EXPECT_FALSE(Vault::of(fs::path()));
}

TEST(VaultTest, newAttachmentsGoWhereObsidianPutsThem) {
    const std::pair<const char*, const char*> cases[] = {
            {R"({})", ""},
            {R"({"attachmentFolderPath": "/"})", ""},
            {R"({"attachmentFolderPath": "Files/Images/"})", "Files/Images"},
            {R"({"attachmentFolderPath": "./"})", "Notes/Sub"},
            {R"({"attachmentFolderPath": "./assets"})", "Notes/Sub/assets"},
            {R"({"attachmentFolderPath": "../../elsewhere"})", ""},
            {"not json", ""},
    };
    for (const auto& [settings, folder]: cases) {
        QTemporaryDir tmp;
        const fs::path root = made(tmp, settings);
        const fs::path note = root / "Notes" / "Sub" / "a.md";
        EXPECT_EQ(Vault::of(note)->attachmentFolder(note), (root / folder).lexically_normal() == root / "" ? root : root / folder)
                << settings;
    }
}

TEST(VaultTest, singleLineBreaksAreShownUnlessItIsStrict) {
    for (const auto& [settings, strict]: {std::pair(R"({})", false), std::pair(R"({"strictLineBreaks": false})", false),
                                          std::pair(R"({"strictLineBreaks": true})", true)}) {
        QTemporaryDir tmp;
        EXPECT_EQ(Vault::of(made(tmp, settings) / "a.md")->strictLineBreaks(), strict) << settings;
    }
}

TEST(VaultTest, filesAreFoundByTheirName) {
    QTemporaryDir tmp;
    const fs::path root = made(tmp, "{}");
    writeFile(root / "Files" / "Deep" / "figure.png", "2");
    writeFile(root / "Files" / "Deep" / "Only.PNG", "3");
    writeFile(root / ".trash" / "gone.png", "4");
    const auto vault = Vault::of(root / "x.md");
    EXPECT_EQ(vault->find("figure.png"), (root / "Files" / "figure.png").string()) << "the shortest path";
    EXPECT_EQ(vault->find("Deep/figure.png"), (root / "Files" / "Deep" / "figure.png").string());
    EXPECT_EQ(vault->find("Files/figure.png"), (root / "Files" / "figure.png").string());
    EXPECT_EQ(vault->find("only.png"), (root / "Files" / "Deep" / "Only.PNG").string());
    EXPECT_EQ(vault->find("../Files/Deep/Only.PNG"), (root / "Files" / "Deep" / "Only.PNG").string());
    EXPECT_EQ(vault->find("gone.png"), "");
    EXPECT_EQ(vault->find("Other/figure.png"), "");
    EXPECT_EQ(vault->linkName(root / "Files" / "Deep" / "Only.PNG"), "Only.PNG");
    EXPECT_EQ(vault->linkName(root / "Files" / "figure.png"), "Files/figure.png") << "two have this name";
}

TEST(VaultTest, aNotesPicturesAreFoundAnywhereInItsVault) {
    QTemporaryDir tmp;
    const fs::path root = made(tmp, "{}");
    const fs::path note = root / "Notes" / "Sub" / "a.md";
    const fs::path outside = root.parent_path() / "b.md";
    {
        const md::images::RootHandle pictures(DocumentImages::markdownRoot(note));
        EXPECT_EQ(md::images::resolve("figure.png"), (root / "Files" / "figure.png").string());
        // Carried in a PDF or a .xopp under the name the text gives it
        const auto carried = DocumentImages::carriedLinks("![[figure.png|200]]\n");
        ASSERT_EQ(carried, std::vector<std::string>{"figure.png"});
        ASSERT_EQ(DocumentImages::picturesData(carried).size(), 1u);
        EXPECT_EQ(DocumentImages::picturesData(carried)[0].second, "png");
    }
    const md::images::RootHandle pictures(DocumentImages::markdownRoot(outside));
    EXPECT_EQ(md::images::resolve("figure.png"), "");
}

// "Remove unused images…" must not offer a picture that only an ![[embed]] names
TEST(VaultTest, anEmbeddedPictureIsUsed) {
    QTemporaryDir tmp;
    const fs::path note = fs::path(tmp.path().toStdString()) / "a.md";
    writeFile(note.parent_path() / "a.assets" / "used.png", "1");
    writeFile(note.parent_path() / "a.assets" / "also.png", "1");
    writeFile(note.parent_path() / "a.assets" / "unused.png", "1");
    EXPECT_EQ(DocumentImages::unusedPictures(note, "![[used.png|100]] ![[a.assets/also.png]]\n"),
              std::vector<fs::path>{note.parent_path() / "a.assets" / "unused.png"});
}

TEST(VaultTest, newNotesGoWhereObsidianPutsThem) {
    const std::pair<const char*, const char*> cases[] = {
            {R"({})", ""},
            {R"({"newFileLocation": "root", "newFileFolderPath": "Inbox"})", ""},
            {R"({"newFileLocation": "current"})", "Notes/Sub"},
            {R"({"newFileLocation": "folder", "newFileFolderPath": "Inbox"})", "Inbox"},
    };
    for (const auto& [settings, folder]: cases) {
        QTemporaryDir tmp;
        const fs::path root = made(tmp, settings);
        const fs::path note = root / "Notes" / "Sub" / "a.md";
        EXPECT_EQ(Vault::of(note)->noteFolder(note), *folder ? root / folder : root) << settings;
    }
}
