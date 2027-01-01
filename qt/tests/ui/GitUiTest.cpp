// Git in the library (qt/docs/features/git.md) in the window: a repository begun, commits, history, a server with its
// login, and a conflict chosen place by place. What git does in the files: qt/tests/git. XQT_GIT_SHOTS=<folder>: pictures.
#include <QTemporaryDir>

#include "UiFixture.h"

#include "../git/GitServer.h"
#include "GitControl.h"
#include "session/DocumentSession.h"
#include "shell/LibraryModel.h"
#include "shell/SystemApps.h"
#include "shell/TabManager.h"
#include "support/TestSupport.h"

using namespace xqt;

namespace {
struct FakeApps: SystemApps {
    bool startLibraryWindow(const QString& folder) override {
        started << folder;
        return true;
    }
    bool moveToTrash(const QString& path) override {
        trashed << path;
        return QFile::remove(path);
    }
    QStringList started, trashed;
};

class GitUiTest: public test::UiFixture, public test::GitTools {
protected:
    void SetUp() override {
        ASSERT_TRUE(tmp.isValid());
        home = QDir(tmp.path()).canonicalPath();
        qputenv("HOME", (home + "/home").toUtf8());  // (no git settings of whoever runs it)
        qputenv("GIT_CONFIG_NOSYSTEM", "1");
        SystemApps::setInstance(&apps);
    }
    void TearDown() override {
        closeApp();
        SystemApps::setInstance(nullptr);
    }
    QString file(const QString& name) const { return home + "/Notes/" + name; }
    GitControl& git_() const { return *qobject_cast<GitControl*>(controller->gitObject()); }
    /// The library with some texts
    void start(QSize size = {1300, 850}) {
        write(file("lecture.typ"), "= Waves\n\nA wave moves energy, not matter.\n\n== Speed\n\nThe speed is $v = lambda f$.\n");
        write(file("todo.md"), "# To do\n\n- read chapter 3\n- hand in sheet 4\n");
        makeController();
        controller->setLibraryRoot(fs::path(file("").chopped(1).toStdString()));
        ASSERT_NO_FATAL_FAILURE(loadWindow({.size = size, .activate = true}));
        ASSERT_TRUE(until([&] { return git_().canBegin() || git_().active(); }));
    }
    QQuickItem* there(const QString& name) {
        QQuickItem* item = nullptr;
        until([&] { return (item = findInScene(name, true)) && item->isEnabled() && item->width() > 0; });
        EXPECT_TRUE(item) << name.toStdString() << " " << note().toStdString();
        return item;
    }
    /// A click once it is there and lies still
    void press(const QString& name, bool closes = true) {
        if (QQuickItem* item = there(name)) {
            QRectF at;
            until([&] { return std::exchange(at, sceneRect(item)) == at && (nextFrame(), sceneRect(item) == at); });
            click(item);
            if (closes && name.endsWith("Yes")) {
                EXPECT_TRUE(until([&] { return !findInScene(name, true); })) << "its dialog closes";
            }
        }
    }
    void put(const QString& field, const QString& text) {
        if (QQuickItem* item = there(field)) {
            item->setProperty("text", text);
        }
    }
    bool idle() {
        return until([&] { return git_().step().isEmpty() && git_().idle(); });
    }
    QString note() const {
        const QQuickItem* item = findInScene("gitNoteText", true);
        return item ? item->property("text").toString() : QString();
    }
    void sheet() {
        QMetaObject::invokeMethod(find("homeView")->property("gitSheet").value<QObject*>(), "showChanges");
        ASSERT_TRUE(waitOpened(gitSheet(), true));
    }
    QObject* gitSheet() const { return find("homeView")->property("gitSheet").value<QObject*>(); }
    void closeSheet() {
        QMetaObject::invokeMethod(gitSheet(), "close");
        ASSERT_TRUE(waitOpened(gitSheet(), false));
    }
    /// A repository with everything committed
    void begun() {
        git::Repo repo = git::Repo::init(file("").chopped(1));
        repo.commit({"lecture.typ", "todo.md"}, "First notes", ann);
        git_().refresh();
        ASSERT_TRUE(until([&] { return git_().active() && !git_().state().value("empty").toBool(); }));
    }
    void shot(const QString& name) {
        if (const QString folder = qEnvironmentVariable("XQT_GIT_SHOTS"); !folder.isEmpty()) {
            wait(700);
            window->grabWindow().save(folder + "/" + name + ".png");
        }
    }
    const git::Person ann{"Ann", "ann@example.org"};
    QTemporaryDir tmp;
    QString home;
    FakeApps apps;
};
}  // namespace

TEST_F(GitUiTest, aRepositoryIsBegunAndCommitted) {
    ASSERT_NO_FATAL_FAILURE(start());
    EXPECT_FALSE(findItem("gitButton", true)) << "no repository: no button";
    ASSERT_NO_FATAL_FAILURE(sheet());
    shot("git-start");
    press("gitBegin");
    press("gitBeginYes");
    ASSERT_TRUE(until([&] { return git_().active(); }));
    EXPECT_TRUE(until([&] { return findItem("gitButton", true); }));
    ASSERT_TRUE(there("gitFile_lecture.typ"));
    EXPECT_TRUE(until([&] { return findInScene("gitMessage", true)->property("text") == "Add lecture.typ and 1 more"; }));
    shot("git-changes-new");

    // Only one of them, and who is it?
    press("gitTick");  // (the first file)
    EXPECT_TRUE(until([&] { return findInScene("gitMessage", true)->property("text") == "Add todo.md"; }));
    press("gitCommit");
    put("gitPersonName", "Ann");
    put("gitPersonEmail", "ann@example.org");
    press("gitPersonYes");
    ASSERT_TRUE(until([&] { return note() == "1 file(s) committed" || note() == "1 file committed"; })) << note().toStdString();
    EXPECT_TRUE(until([&] { return git_().state().value("files").toList().size() == 1; }));
    const auto log = git::Repo(file("").chopped(1)).log({}, 5);
    ASSERT_EQ(log.size(), 1u);
    EXPECT_EQ(log[0].title, "Add todo.md");
    EXPECT_EQ(log[0].author.email, "ann@example.org");
}

TEST_F(GitUiTest, whatIsWrittenIsSavedAndCommitted) {
    ASSERT_NO_FATAL_FAILURE(start());
    ASSERT_NO_FATAL_FAILURE(begun());
    ASSERT_TRUE(controller->openPath(file("lecture.typ")));
    ASSERT_TRUE(until([&] { return findItem("typstArea", true) != nullptr; }));
    findItem("typstArea", true)->setProperty("text", "= Waves\n\nA wave moves energy, but no matter.\n");
    ASSERT_TRUE(until([&] { return controller->tabManager().currentSession()->isModified(); }));
    controller->setHomeVisible(true);
    git_().givePerson("Ann", "ann@example.org");
    git_().commit({"lecture.typ"}, "Shorter");
    EXPECT_TRUE(until([&] { return git::Repo(file("").chopped(1)).log({}, 1).front().title == "Shorter"; }));
    EXPECT_EQ(git::Repo(file("").chopped(1)).fileAt("HEAD", "lecture.typ"), "= Waves\n\nA wave moves energy, but no matter.\n");
}

TEST_F(GitUiTest, aChangeIsShownAndDiscarded) {
    ASSERT_NO_FATAL_FAILURE(start());
    ASSERT_NO_FATAL_FAILURE(begun());
    write(file("lecture.typ"), "= Waves\n\nA wave moves energy, but no matter.\n\n== Speed\n\nThe speed is $v = lambda f$.\n\nIt does not depend on the amplitude.\n");
    write(file("new.txt"), "x\n");
    git_().refresh();
    ASSERT_TRUE(until([&] { return findItem("gitButtonCount", true); }));
    EXPECT_TRUE(until([&] { return findItem("uncommittedMark", true); })) << "on its card";
    shot("git-library");
    press("gitButton");
    shot("git-changes");
    press("gitFile_lecture.typ");
    QQuickItem* list = there("gitCompareList");
    ASSERT_TRUE(list);
    EXPECT_TRUE(until([&] { return findInScene("gitCompareSum", true)->property("text").toString().contains("+3"); })) << findInScene("gitCompareSum", true)->property("text").toString().toStdString();
    shot("git-compare");
    press("gitDiscardOne");
    press("gitConfirmYes");
    ASSERT_TRUE(until([&] { return read(file("lecture.typ")).contains("not matter"); }));
    EXPECT_EQ(apps.trashed, QStringList{file("lecture.typ")});
    EXPECT_TRUE(until([&] { return git_().state().value("files").toList().size() == 1; }));
}

TEST_F(GitUiTest, anOldVersionIsOpenedAndRestored) {
    ASSERT_NO_FATAL_FAILURE(start());
    ASSERT_NO_FATAL_FAILURE(begun());
    git::Repo repo(file("").chopped(1));
    const QString first = repo.log({}, 1).front().id;
    write(file("todo.md"), "# To do\n\n- hand in sheet 5\n");
    repo.commit({"todo.md"}, "Sheet 4 is done", ann);
    write(file("lecture.typ"), "= Waves\n");
    repo.commit({"lecture.typ"}, "Shorter", ann);
    git_().refresh();
    ASSERT_NO_FATAL_FAILURE(sheet());
    press("gitTab_history");
    there("gitCommit_2");
    shot("git-history");
    press("gitCommit_1");
    press("gitCommitFile_todo.md");
    there("gitCompareList");
    press("gitBack");
    press("gitBack");
    there("gitCommit_2");

    // A file's own: two of the three
    QMetaObject::invokeMethod(gitSheet(), "showHistory", Q_ARG(QVariant, "todo.md"), Q_ARG(QVariant, true));
    EXPECT_TRUE(until([&] { return git_().commits().size() == 2; }));
    press("gitCommit_1");
    press("gitOpenVersion");
    ASSERT_TRUE(until([&] { return !controller->homeVisible() && controller->tabManager().currentSession(); }));
    EXPECT_TRUE(controller->property("title").toString().contains("(" + first.left(7) + ")")) << controller->property("title").toString().toStdString();
    EXPECT_FALSE(controller->property("textEditable").toBool()) << "to read only";
    controller->setHomeVisible(true);

    QMetaObject::invokeMethod(gitSheet(), "showHistory", Q_ARG(QVariant, "todo.md"), Q_ARG(QVariant, true));
    press("gitCommit_1");
    press("gitRestore");
    press("gitConfirmYes");
    EXPECT_TRUE(until([&] { return read(file("todo.md")).contains("sheet 4"); }));
}

TEST_F(GitUiTest, theEditorComparesWithTheLastCommit) {
    ASSERT_NO_FATAL_FAILURE(start());
    write(file("a.txt"), "one\ntwo\n");
    ASSERT_NO_FATAL_FAILURE(begun());
    git::Repo(file("").chopped(1)).commit({"a.txt"}, "a", ann);
    write(file("a.txt"), "one\ntwo\nthree\n");
    git_().refresh();
    ASSERT_TRUE(controller->openPath(file("a.txt")));
    ASSERT_TRUE(until([&] { return findItem("textArea", true) != nullptr; }));
    QMetaObject::invokeMethod(findItem("textEditor", true), "showChanges");
    press("textChangesCommitted");
    EXPECT_TRUE(until([&] { return findItem("textChangesCount", true) && findItem("textChangesCount", true)->property("text").toString().contains("+1"); }));
    shot("git-editor");
}

TEST_F(GitUiTest, aServerItsLoginAndAConflict) {
    test::GitServer server;
    if (!test::GitServer::possible()) {
        GTEST_SKIP() << "needs the programs git and python3";
    }
    ASSERT_TRUE(server.start(home + "/server"));
    ASSERT_NO_FATAL_FAILURE(start());
    ASSERT_NO_FATAL_FAILURE(begun());
    git(file(""), {"config", "user.name", "Ann"});
    git(file(""), {"config", "user.email", "ann@example.org"});
    git_().refresh();
    ASSERT_NO_FATAL_FAILURE(sheet());
    press("gitAddServer");
    put("gitServerAddress", server.url().toString());
    shot("git-server");
    press("gitServerYes");
    ASSERT_TRUE(until([&] { return !git_().state().value("server").toString().isEmpty(); }));
    ASSERT_TRUE(idle());
    press("gitSync");
    put("gitUser", "me");
    put("gitPassword", "wrong");
    press("gitLoginYes", false);  // (it comes again)
    ASSERT_TRUE(until([&] { return findInScene("gitLoginRefused", true); }));
    put("gitPassword", "secret");
    shot("git-login");
    press("gitLoginYes");
    if (!until([&] { return note().contains("1 sent"); })) {
        shot("failed");
        FAIL() << note().toStdString();
    }
    EXPECT_EQ(git(home + "/server/r.git", {"log", "--format=%s"}), "First notes");

    // Another device changed the same line, and another one
    const QString other = home + "/other";
    git(home, {"clone", "-q", home + "/server/r.git", other});
    write(other + "/todo.md", "# To do\n\n- read chapter 3 and 4\n- hand in sheet 4\n- print the slides\n");
    git(other, {"commit", "-qam", "More to do"});
    git(other, {"push", "-q"});
    write(file("todo.md"), "# To do this week\n\n- read chapter 3 until Friday\n- hand in sheet 4\n");
    git_().refresh();
    there("gitFile_todo.md");
    press("gitSync");
    there("gitConflict_todo.md");
    EXPECT_TRUE(read(file("todo.md")).contains("until Friday")) << "as it was left";
    EXPECT_EQ(note(), "") << "not what the Sync before said";
    shot("git-conflict-list");
    press("gitChoosePlaces");
    EXPECT_TRUE(until([&] { return git_().pieces().size() >= 3; }));
    there("gitPieces");
    const QVariantList pieces = git_().pieces();
    for (int i = 0; i < pieces.size(); ++i) {
        if (pieces[i].toMap().value("conflict").toBool()) {
            press("gitPiece" + QString::number(i) + "both");
        }
    }
    shot("git-conflict");
    press("gitUseResult");
    press("gitFinishMerge");
    ASSERT_TRUE(until([&] { return git(home + "/server/r.git", {"show", "main:todo.md"}).contains("until Friday"); }));
    EXPECT_TRUE(until([&] { return read(file("todo.md")).contains("print the slides"); }));
    EXPECT_TRUE(read(file("todo.md")).contains("3 and 4"));
    EXPECT_TRUE(until([&] { return findInScene("gitNothing", true); }));
}

TEST_F(GitUiTest, aRepositoryIsGotFromAServer) {
    test::GitServer server;
    if (!test::GitServer::possible()) {
        GTEST_SKIP() << "needs the programs git and python3";
    }
    ASSERT_TRUE(server.start(home + "/server"));
    ASSERT_NO_FATAL_FAILURE(start());
    git(home, {"clone", "-q", home + "/server/r.git", home + "/other"});
    write(home + "/other/a.md", "hello\n");
    git(home + "/other", {"add", "."});
    git(home + "/other", {"commit", "-qm", "a"});
    git(home + "/other", {"push", "-q"});
    QUrl address = server.url();
    EXPECT_EQ(git_().nameOf(address.toString()), "r");
    EXPECT_NE(git_().problemOf("http://example.org/a.git"), "");
    EXPECT_EQ(git_().problemOf("git@example.org:me/a.git"), "");
    address.setUserInfo("me:secret");  // (in the address: taken as the login)
    const QString name = QStringLiteral("git-ui-test-%1").arg(QCoreApplication::applicationPid());
    git_().clone(address.toString(), name);
    ASSERT_TRUE(until([&] { return !apps.started.isEmpty(); }));
    const QString folder = apps.started.front();
    EXPECT_TRUE(folder.endsWith(name));
    EXPECT_EQ(read(folder + "/a.md"), "hello\n");
    EXPECT_FALSE(read(folder + "/.git/config").contains("secret"));
    ASSERT_TRUE(folder.endsWith(name));
    QDir(folder).removeRecursively();
}

TEST_F(GitUiTest, onAPhone) {
    ASSERT_NO_FATAL_FAILURE(start({400, 800}));
    ASSERT_NO_FATAL_FAILURE(begun());
    write(file("todo.md"), "# To do\n\n- read chapter 3 until Friday\n- hand in sheet 4\n");
    git_().refresh();
    ASSERT_TRUE(until([&] { return git_().state().value("files").toList().size() == 1; }));
    ASSERT_NO_FATAL_FAILURE(sheet());
    for (const char* name: {"gitFile_todo.md", "gitCommit", "gitBranchButton", "gitMore"}) {
        QQuickItem* item = there(name);
        ASSERT_TRUE(item);
        EXPECT_GE(sceneRect(item).left(), 0) << name;
        EXPECT_LE(sceneRect(item).right(), 400) << name;
    }
    shot("git-phone-changes");
    press("gitFile_todo.md");
    there("gitCompareList");
    shot("git-phone-compare");
}
