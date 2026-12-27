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

// The copy was moved in the library: the same name and size there is said, and the choice is that one or another copy.
// Changed since (only the name is the same): an edited version. Cancel opens nothing.
TEST_F(OpenedFilesTest, aFileThatIsInTheLibraryAlreadyIsAskedAbout) {
    set("copyOpenedFiles", true);
    write(library() / "Uni" / "todo.md", "# To do\n");
    ASSERT_NO_FATAL_FAILURE(loadWindow());
    auto* dialog = find<QObject>("openedExistsDialog");
    ASSERT_NE(dialog, nullptr);
    auto text = [&] { return findInScene("openedExistsText", true)->property("text").toString(); };

    open(outside / "todo.md");
    ASSERT_TRUE(waitOpened(dialog, true));
    EXPECT_TRUE(text().contains("same name and size")) << text().toStdString();
    EXPECT_TRUE(text().contains("/Uni")) << "where it is: " << text().toStdString();
    key(Qt::Key_Escape);
    ASSERT_TRUE(waitOpened(dialog, false));
    EXPECT_EQ(shown(), fs::path());
    EXPECT_FALSE(fs::exists(library() / "Imported"));

    open(outside / "todo.md");
    ASSERT_TRUE(waitOpened(dialog, true));
    click(findInScene("openedExistsOpen", true));
    ASSERT_TRUE(waitOpened(dialog, false));
    until([&] { return shown() == library() / "Uni" / "todo.md"; });
    EXPECT_FALSE(fs::exists(library() / "Imported"));

    write(library() / "Uni" / "todo.md", "# To do\n\n- more\n");
    open(outside / "todo.md");
    ASSERT_TRUE(waitOpened(dialog, true));
    EXPECT_TRUE(dialog->property("title").toString().contains("edited version"));
    click(findInScene("openedExistsAnother", true));
    ASSERT_TRUE(waitOpened(dialog, false));
    until([&] { return shown() == library() / "Imported" / "todo.md"; });

    // That copy is known and where it was put: opened without a question
    controller->closeTab(controller->currentTab());
    open(outside / "todo.md");
    until([&] { return shown() == library() / "Imported" / "todo.md"; });
    EXPECT_FALSE(dialog->property("visible").toBool());
}

// Several files at once: one question after the other, each for its file
TEST_F(OpenedFilesTest, severalFilesInTheLibraryAreAskedAboutInTurn) {
    set("copyOpenedFiles", true);
    write(library() / "todo.md", "# To do\n");
    write(library() / "ideas.md", "# Other ideas\n");
    ASSERT_NO_FATAL_FAILURE(loadWindow());
    auto* dialog = find<QObject>("openedExistsDialog");
    controller->openPaths({QString::fromStdString((outside / "todo.md").string()),
                           QString::fromStdString((outside / "ideas.md").string())});
    ASSERT_TRUE(waitOpened(dialog, true));
    EXPECT_EQ(dialog->property("name").toString(), "todo.md");
    click(findInScene("openedExistsOpen", true));
    until([&] { return dialog->property("name").toString() == "ideas.md" && dialog->property("opened").toBool(); });
    EXPECT_FALSE(dialog->property("same").toBool());
    click(findInScene("openedExistsAnother", true));
    until([&] { return shown() == library() / "Imported" / "ideas.md"; });
    ASSERT_TRUE(waitOpened(dialog, false));
}
