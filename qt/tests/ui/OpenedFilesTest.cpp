/*
 * xournal-qt: what the window asks before a file from outside the libraries is opened (qt/docs/features/library.md,
 * "Files opened from elsewhere"; OpenedFileDialogs.qml, AppOpenedCopies.cpp).
 *
 * @license GNU GPLv2 or later
 */
#include <fstream>

#include <QTemporaryDir>
#include <QUrl>
#include <gtest/gtest.h>

#include "session/DocumentSession.h"
#include "shell/Library.h"
#include "shell/SettingsModel.h"
#include "shell/TabManager.h"

#include "UiFixture.h"

using namespace xqt;

class OpenedFilesTest: public xqt::test::UiFixture {
protected:
    void SetUp() override {
        root = fs::path(dir.path().toStdString());
        folders.appDocuments = root / "Documents";
        folders.appDownloads = root / "Downloads";
        Library::setPlatformFolders(&folders);
        write(outside / "todo.md", "# To do\n");
        write(outside / "ideas.md", "# Ideas\n");
        fs::create_directories(library());
        makeController();
        controller->setLibraryRoot(library());
        set("copyOpenedFiles", false);
        set("copyOpenedFilesAsked", false);
    }
    void TearDown() override {
        set("copyOpenedFiles", false);
        UiFixture::TearDown();
        Library::setPlatformFolders(nullptr);
    }
    static void write(const fs::path& file, const char* text) {
        fs::create_directories(file.parent_path());
        std::ofstream(file, std::ios::binary) << text;
    }
    fs::path library() const { return Library::defaultRoot(); }
    void set(const char* key, bool on) { settings()->set(key, on); }
    bool isSet(const char* key) { return settings()->get(key).toBool(); }
    SettingsModel* settings() { return qobject_cast<SettingsModel*>(controller->settingsModel()); }
    void open(const fs::path& file) {
        controller->openUrls({QUrl::fromLocalFile(QString::fromStdString(file.string()))});
    }
    fs::path shown() const {
        auto* s = controller->tabManager().currentSession();
        return s ? s->documentFile() : fs::path();
    }

    QTemporaryDir dir;
    fs::path root;
    fs::path outside = fs::path(dir.path().toStdString()) / "Elsewhere";
    PlatformFolders folders;
};

// The first file from outside: asked once whether to copy, with where the setting is; "where it is" keeps it off
TEST_F(OpenedFilesTest, theFirstFileFromOutsideAsksOnce) {
    ASSERT_NO_FATAL_FAILURE(loadWindow());
    auto* dialog = find<QObject>("copyOpenedDialog");
    ASSERT_NE(dialog, nullptr);
    open(outside / "todo.md");
    ASSERT_TRUE(waitOpened(dialog, true));
    EXPECT_NE(shown(), outside / "todo.md") << "not before the answer";
    const QString text = findInScene("copyOpenedText", true)->property("text").toString();
    EXPECT_TRUE(text.contains("todo.md"));
    EXPECT_TRUE(text.contains("Copy files I open into the library")) << "names the setting";
    click(findInScene("copyOpenedHere", true));
    ASSERT_TRUE(waitOpened(dialog, false));
    until([&] { return shown() == outside / "todo.md"; });
    EXPECT_FALSE(isSet("copyOpenedFiles"));
    EXPECT_FALSE(fs::exists(library() / "Imported"));

    open(outside / "ideas.md");
    EXPECT_EQ(shown(), outside / "ideas.md") << "not asked again";
}

// A file on the command line comes before the window: the question waits for it. "Copy" turns the setting on.
TEST_F(OpenedFilesTest, aFileGivenBeforeTheWindowIsAskedForInIt) {
    open(outside / "todo.md");
    open(outside / "ideas.md");
    ASSERT_NO_FATAL_FAILURE(loadWindow());
    auto* dialog = find<QObject>("copyOpenedDialog");
    ASSERT_TRUE(waitOpened(dialog, true));
    click(findInScene("copyOpenedCopy", true));
    ASSERT_TRUE(waitOpened(dialog, false));
    until([&] { return shown() == library() / "Imported" / "ideas.md"; });
    EXPECT_TRUE(fs::exists(library() / "Imported" / "todo.md")) << "both files that waited";
    EXPECT_TRUE(isSet("copyOpenedFiles"));
}

// Esc opens the file where it is, and counts as the answer. The setting changed in the settings: never asked.
TEST_F(OpenedFilesTest, escapeOpensItWhereItIsAndTheSettingAnswersToo) {
    ASSERT_NO_FATAL_FAILURE(loadWindow());
    auto* dialog = find<QObject>("copyOpenedDialog");
    open(outside / "todo.md");
    ASSERT_TRUE(waitOpened(dialog, true));
    key(Qt::Key_Escape);
    until([&] { return shown() == outside / "todo.md"; });
    EXPECT_TRUE(isSet("copyOpenedFilesAsked"));

    set("copyOpenedFilesAsked", false);
    set("copyOpenedFiles", true);
    EXPECT_TRUE(isSet("copyOpenedFilesAsked"));
}
