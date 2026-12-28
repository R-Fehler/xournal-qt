/*
 * xournal-qt: the library's audio memos in the real window (qt/docs/features/audio.md, "Memos"), with the fake microphone
 * and speaker: recorded from the sidebar, played on whatever is shown, renamed, given a text, deleted; and what a
 * launcher's shortcut asks for.
 *
 * @license GNU GPLv2 or later
 */
#include <functional>

#include <QCoreApplication>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>
#include <gtest/gtest.h>

#include "audio/AudioDevice.h"
#include "audio/FakeAudio.h"
#include "shell/LibraryModel.h"
#include "shell/MemosModel.h"
#include "shell/SystemApps.h"

#include "AppController.h"
#include "AudioControl.h"
#include "UiFixture.h"
#include "support/TestSupport.h"

namespace fs = std::filesystem;
using xqt::test::readFile;
using xqt::test::writeFile;

namespace {
struct FakeTrash: xqt::SystemApps {
    bool moveToTrash(const QString& path) override { return fs::remove(fs::path(path.toStdString())); }
};

class MemosUiTest: public xqt::test::UiFixture {
protected:
    void SetUp() override {
        ASSERT_TRUE(tmp.isValid());
        xqt::SystemApps::setInstance(&trash);
        xqt::audio::useFakeDevices(true);
        xqt::audio::fake::reset();
        root = fs::path(tmp.path().toStdString()) / "Library";
        writeFile(root / "lecture.md", "# Lecture\n");
        fs::create_directories(root / "Uni");
        makeController();
        controller->setLibraryRoot(root);
        ASSERT_NO_FATAL_FAILURE(loadWindow({.size = QSize(1400, 900)}));
        controller->setHomeVisible(true);
        wait(200);
    }
    void TearDown() override {
        xqt::AudioControl::setPermissionAccess({});
        closeApp();
        xqt::audio::fake::reset();
        xqt::audio::useFakeDevices(false);
        xqt::SystemApps::setInstance(nullptr);
    }
    /// Also in a menu
    QQuickItem* shown(const QString& name) const { return findInScene(name, true); }
    QQuickItem* waitFor(const QString& name) {
        until([&] { return shown(name) != nullptr; });
        return shown(name);
    }
    using UiFixture::click;
    void click(const QString& name) {
        QQuickItem* i = waitFor(name);
        ASSERT_NE(i, nullptr) << name.toStdString();
        wait(250);  // (a menu or a drawer has settled)
        click(i);
    }
    xqt::AudioControl* audio() const { return qobject_cast<xqt::AudioControl*>(controller->audioObject()); }
    xqt::MemosModel* memos() const { return qobject_cast<xqt::MemosModel*>(controller->memosModel()); }
    fs::path fileOf(int row) const {
        return memos()->data(memos()->index(row), xqt::MemosModel::PathRole).toString().toStdString();
    }

    FakeTrash trash;
    QTemporaryDir tmp;
    fs::path root;
};
}  // namespace

// The "+" beside Memos records at once; the pill at the bottom stops it, and the memo is in the list. It is played,
// named, given a text and deleted there
TEST_F(MemosUiTest, recordedPlayedNamedAndDeleted) {
    click(inLibrarySidebar("memosPageButtonAdd"));
    ASSERT_TRUE(until([&] { return audio()->recordingMemo(); }));
    ASSERT_NE(waitFor("memosView"), nullptr);
    QQuickItem* pill = waitFor("recordingPill");
    ASSERT_NE(pill, nullptr) << "on the home screen, too";
    const QRectF at = pill->mapRectToScene(pill->boundingRect());
    EXPECT_GT(at.top(), window->height() / 2);
    EXPECT_LE(at.bottom(), window->height()) << "all of it";
    ASSERT_TRUE(until([&] { return audio()->recordedMs() >= 300; }));
    EXPECT_EQ(memos()->count(), 0) << "not before it is done";
    ASSERT_NO_FATAL_FAILURE(click("recordingStop"));
    ASSERT_TRUE(until([&] { return memos()->count() == 1; }));
    EXPECT_EQ(fileOf(0).parent_path(), root / "Memos");

    ASSERT_NO_FATAL_FAILURE(click("memoPlay"));
    ASSERT_TRUE(until([&] { return audio()->playing(); }));
    EXPECT_EQ(audio()->playFile().toStdString(), fileOf(0).string());
    ASSERT_NE(waitFor("playbackPill"), nullptr);
    EXPECT_EQ(shown("playbackReplay"), nullptr) << "there is no writing with it";
    // It goes on in a document opened meanwhile
    audio()->pausePlayback();
    ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "lecture.md").string())));
    ASSERT_TRUE(until([&] { return !controller->homeVisible(); }));
    EXPECT_TRUE(audio()->playing());
    ASSERT_NO_FATAL_FAILURE(click("playbackClose"));
    EXPECT_FALSE(audio()->playing());
    controller->setHomeVisible(true);

    ASSERT_NO_FATAL_FAILURE(click("memoMore"));
    ASSERT_NO_FATAL_FAILURE(click("renameMemoItem"));
    ASSERT_NE(waitFor("memoNameField"), nullptr);
    until([&] { return window->activeFocusItem() && window->activeFocusItem()->objectName() == "memoNameField"; });
    type("lab talk");
    QTest::keyClick(window, Qt::Key_Return);
    ASSERT_TRUE(until([&] { return fs::exists(root / "Memos" / "lab talk.ogg"); }));

    ASSERT_NO_FATAL_FAILURE(click("memoMore"));
    ASSERT_NO_FATAL_FAILURE(click("memoNoteItem"));
    until([&] { return window->activeFocusItem() && window->activeFocusItem()->objectName() == "memoNoteField"; });
    type("ask again");
    QTest::keyClick(window, Qt::Key_Return);
    ASSERT_TRUE(until([&] { return shown("memoNote") != nullptr; }));
    EXPECT_EQ(readFile(root / "Memos" / "lab talk.md"), "ask again\n");

    ASSERT_NO_FATAL_FAILURE(click("memoMore"));
    ASSERT_NO_FATAL_FAILURE(click("removeMemoItem"));
    QObject* dialog = nullptr;
    ASSERT_TRUE(until([&] {
        dialog = window->findChild<QObject*>("removeMemoDialog");
        return dialog && dialog->property("opened").toBool();
    }));
    QMetaObject::invokeMethod(dialog, "accept");
    ASSERT_TRUE(until([&] { return memos()->count() == 0; }));
    EXPECT_FALSE(fs::exists(root / "Memos" / "lab talk.ogg"));
    EXPECT_FALSE(fs::exists(root / "Memos" / "lab talk.md"));
}

// The microphone asked for first: the memo starts with the yes, not a document's recording
TEST_F(MemosUiTest, theQuestionForTheMicrophoneStartsTheMemo) {
    std::function<void(bool)> answer;
    xqt::AudioControl::setPermissionAccess(
            {[] { return xqt::AudioControl::Permission::Undetermined; },
             [&](QObject*, std::function<void(bool)> a) { answer = std::move(a); }});
    click(inLibrarySidebar("memosPageButtonAdd"));
    ASSERT_TRUE(until([&] { return bool(answer); }));
    EXPECT_FALSE(audio()->recording());
    xqt::AudioControl::setPermissionAccess({[] { return xqt::AudioControl::Permission::Granted; }, {}});
    answer(true);
    ASSERT_TRUE(until([&] { return audio()->recordingMemo(); }));
    audio()->stopRecording();
}

// A launcher's shortcut: a memo or a to-do at the top of the library, whatever folder and document are shown
TEST_F(MemosUiTest, theShortcutsOfTheLauncher) {
    auto* library = qobject_cast<xqt::LibraryModel*>(controller->libraryModel());
    ASSERT_NE(library, nullptr);
    library->setFolder("Uni");
    ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "lecture.md").string())));
    ASSERT_TRUE(until([&] { return !controller->homeVisible(); }));
    EXPECT_FALSE(controller->quickAction("something"));
    EXPECT_TRUE(controller->quickAction("new-memo"));
    ASSERT_TRUE(until([&] { return audio()->recordingMemo(); }));
    EXPECT_TRUE(controller->homeVisible());
    EXPECT_EQ(fs::path(audio()->memoFile().toStdString()).parent_path(), root / "Memos");
    audio()->stopRecording();
    EXPECT_TRUE(controller->quickAction("new-todo"));
    ASSERT_TRUE(until([&] {
        return window->activeFocusItem() && window->activeFocusItem()->objectName() == "newTodoField";
    }));
    type("call mum");
    QTest::keyClick(window, Qt::Key_Return);
    EXPECT_EQ(readFile(root / "To-dos" / "To-dos.md"), "- [ ] call mum\n");
}
