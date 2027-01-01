// Git in the library (qt/docs/features/git.md) in the window: a repository begun, commits, history, a server with its
// login, and a conflict chosen place by place. What git does in the files: qt/tests/git. XQT_GIT_SHOTS=<folder>: pictures.
#include <QTemporaryDir>

#include "UiFixture.h"

#include "../git/GitServer.h"
#include "GitControl.h"
#include "LoginStore.h"
#include "SourceChanges.h"
#include "SourceControl.h"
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

/// A keychain that is a list; it answers later, as the system's does
struct FakeKeychain: LoginStore {
    bool available() const override { return there; }
    void read(const QString& server, std::function<void(std::optional<git::Login>)> then) override {
        reads << server;
        if (!silent) {
            QTimer::singleShot(20, qApp, [this, server, then] { then(logins.contains(server) ? std::optional(logins[server]) : std::nullopt); });
        }
    }
    void write(const QString& server, const git::Login& login, std::function<void(QString)> then) override {
        if (problem.isEmpty()) {
            logins[server] = login;
        }
        QTimer::singleShot(20, qApp, [this, then] { then(problem); });
    }
    void remove(const QString& server, std::function<void(QString)> then) override {
        logins.remove(server);
        QTimer::singleShot(20, qApp, [then] { then({}); });
    }
    bool there = true, silent = false;
    QString problem;
    QMap<QString, git::Login> logins;
    QStringList reads;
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
        LoginStore::setInstance(nullptr);
    }
    /// A server whose repository the library is connected to, with "First notes" to send
    void connected() {
        if (!test::GitServer::possible()) {
            GTEST_SKIP() << "needs the programs git and python3";
        }
        LoginStore::setInstance(&keychain);
        ASSERT_TRUE(server.start(home + "/server"));
        name = git::serverOf(server.url());
        ASSERT_NO_FATAL_FAILURE(start());
        ASSERT_NO_FATAL_FAILURE(begun());
        git(file(""), {"config", "user.name", "Ann"});
        git(file(""), {"config", "user.email", "ann@example.org"});
        git_().setServer(server.url().toString());
        ASSERT_TRUE(until([&] { return !git_().state().value("server").toString().isEmpty(); }));
        ASSERT_NO_FATAL_FAILURE(sheet());
        ASSERT_TRUE(idle());
    }
    bool sent() { return until([&] { return note().contains("1 sent"); }); }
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
        if (there(name)) {
            // (looked for each time: a list may make its rows anew while it is laid out)
            QPointer<QQuickItem> item;
            QRectF at;
            until([&] {
                const QPointer<QQuickItem> before = std::exchange(item, findInScene(name, true));
                const QRectF was = std::exchange(at, item ? sceneRect(item) : QRectF());
                nextFrame();
                return item && item == before && at == was && sceneRect(item) == at;
            });
            ASSERT_TRUE(item) << name.toStdString();
            click(item);
            if (closes && name.endsWith("Yes")) {
                EXPECT_TRUE(until([&] { return !findInScene(name, true); })) << "its dialog closes";
            }
        }
    }
    SourceChanges& changes() const { return *findItem("textEditor", true)->property("document").value<SourceDocument*>()->changes(); }
    /// The marks in the margin: "+1:2" (lines 1 and 2 are saved, not committed), "!" not saved, "<3" removed before line 3
    QStringList marks() const {
        QStringList all;
        for (const auto& m: changes().marks()) {
            all << (m.count == 0 ? QStringLiteral("<%1").arg(m.line) : QStringLiteral("+%1:%2").arg(m.line).arg(m.count)) + (m.unsaved ? "!" : "");
        }
        return all;
    }
    bool marked(const QStringList& wanted) {
        const bool good = until([&] { return marks() == wanted; });
        EXPECT_EQ(marks().join(" ").toStdString(), wanted.join(" ").toStdString());
        return good;
    }
    void openText(const QString& path) {
        ASSERT_TRUE(controller->openPath(path));
        ASSERT_TRUE(until([&] { return findItem("textArea", true) && findItem("textArea", true)->hasActiveFocus(); }));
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
    FakeKeychain keychain;
    test::GitServer server;
    QString name;  ///< of the server, in the keychain
};
}  // namespace

// (each test is a process of its own: no login is known at its beginning, as after a start of the app)
TEST_F(GitUiTest, aLoginThatWorkedGoesToTheKeychain) {
    ASSERT_NO_FATAL_FAILURE(connected());
    if (IsSkipped()) {
        return;
    }
    press("gitSync");
    put("gitUser", "me");
    put("gitPassword", "wrong");
    ASSERT_TRUE(there("gitKeepLogin"));
    EXPECT_EQ(keychain.reads, QStringList{name}) << "it was asked first";
    press("gitLoginYes", false);
    ASSERT_TRUE(until([&] { return findInScene("gitLoginRefused", true); }));
    EXPECT_TRUE(keychain.logins.isEmpty()) << "not one that was refused";
    put("gitPassword", "secret");
    shot("git-login-keep");
    press("gitLoginYes");
    ASSERT_TRUE(sent()) << note().toStdString();
    ASSERT_TRUE(until([&] { return keychain.logins.contains(name); }));
    EXPECT_EQ(keychain.logins[name].user, "me");
    EXPECT_EQ(keychain.logins[name].password, "secret");
    EXPECT_FALSE(read(file(".git/config")).contains("secret"));

    press("gitMore");
    press("gitForgetLogin");
    EXPECT_TRUE(until([&] { return keychain.logins.isEmpty() && note().contains("forgotten"); })) << note().toStdString();
}

TEST_F(GitUiTest, theLoginComesFromTheKeychain) {
    ASSERT_NO_FATAL_FAILURE(connected());
    if (IsSkipped()) {
        return;
    }
    keychain.logins[name] = {"me", "secret"};
    press("gitSync");
    ASSERT_TRUE(sent()) << note().toStdString();
    EXPECT_FALSE(findInScene("gitPassword", true)) << "nobody was asked";
    press("gitSync");
    ASSERT_TRUE(until([&] { return note().contains("up to date"); }));
    EXPECT_EQ(keychain.reads.size(), 1) << "once while the app runs";
}

TEST_F(GitUiTest, aLoginTheServerTakesNoMoreIsAskedForAgain) {
    ASSERT_NO_FATAL_FAILURE(connected());
    if (IsSkipped()) {
        return;
    }
    keychain.logins[name] = {"me", "expired"};
    press("gitSync");
    ASSERT_TRUE(until([&] { return findInScene("gitLoginRefused", true); }));
    EXPECT_EQ(there("gitUser")->property("text").toString(), "me");
    put("gitPassword", "secret");
    press("gitKeepLogin");  // not this one
    press("gitLoginYes");
    ASSERT_TRUE(sent()) << note().toStdString();
    EXPECT_TRUE(until([&] { return keychain.logins.isEmpty(); })) << "the old one does not come back";
}

TEST_F(GitUiTest, aKeychainThatDoesNotOpenIsInNobodysWay) {
    ASSERT_NO_FATAL_FAILURE(connected());
    if (IsSkipped()) {
        return;
    }
    keychain.silent = true;  // (its window waits for a password)
    keychain.problem = "locked";
    press("gitSync");
    press("gitStop");
    ASSERT_TRUE(idle());
    press("gitSync");
    put("gitUser", "me");
    put("gitPassword", "secret");
    press("gitLoginYes");
    EXPECT_TRUE(until([&] { return note().contains("locked"); })) << note().toStdString();
    EXPECT_EQ(git(home + "/server/r.git", {"log", "--format=%s"}), "First notes") << "it was sent all the same";
}

TEST_F(GitUiTest, whatIsNewOnTheServerIsSeenWhenTheLibraryOpens) {
    if (!test::GitServer::possible()) {
        GTEST_SKIP() << "needs the programs git and python3";
    }
    LoginStore::setInstance(&keychain);
    ASSERT_TRUE(server.start(home + "/server"));
    name = git::serverOf(server.url());
    // The library is as it was left; another device has sent something since
    write(file("lecture.typ"), "= Waves\n");
    git::Repo repo = git::Repo::init(file("").chopped(1));
    repo.setRemote(server.url());
    repo.commit({"lecture.typ"}, "First", ann);
    std::atomic_bool never = false;
    const auto network = [&] { return std::make_unique<git::Network>(server.url(), git::Login{"me", "secret"}, never, [](const QString&, qint64, qint64) {}); };
    repo.push(*network());
    git::Repo::clone(server.url(), home + "/other", *network());
    write(home + "/other/lecture.typ", "= Waves\n\nNew.\n");
    git::Repo other(home + "/other");
    other.commit({"lecture.typ"}, "Second", ann);
    other.push(*network());

    keychain.logins[name] = {"me", "secret"};
    ASSERT_NO_FATAL_FAILURE(start());  // (it writes the texts of the other tests)
    ASSERT_TRUE(until([&] { return git_().state().value("behind").toInt() == 1; }));
    EXPECT_EQ(keychain.reads, QStringList{name});
    EXPECT_TRUE(until([&] { const auto* text = findItem("gitButtonText", true); return text && text->property("text").toString().contains("↓"); }));
    EXPECT_TRUE(until([&] { const auto* text = findItem("snackbarText", true); return text && text->property("text").toString().contains("on the server"); }));
    shot("git-news");
    EXPECT_FALSE(read(file("lecture.typ")).contains("New.")) << "nothing is changed by it";

    // … and not if it is switched off
    press("snackbarAction");
    ASSERT_TRUE(waitOpened(gitSheet(), true));
    EXPECT_TRUE(until([&] { return findInScene("gitServerText", true)->property("text").toString().contains("1"); }));
    press("gitMore");
    shot("git-news-menu");
    press("gitLooksForNews");
    EXPECT_TRUE(until([&] { return !git_().looksForNews(); }));
}

TEST_F(GitUiTest, aServerThatWantsALoginIsLeftAloneWhenTheLibraryOpens) {
    if (!test::GitServer::possible()) {
        GTEST_SKIP() << "needs the programs git and python3";
    }
    LoginStore::setInstance(&keychain);
    ASSERT_TRUE(server.start(home + "/server"));
    git::Repo::init(file("").chopped(1)).setRemote(server.url());
    ASSERT_NO_FATAL_FAILURE(start());
    ASSERT_TRUE(until([&] { return keychain.reads.size() == 1; }));
    wait(300);
    EXPECT_FALSE(findInScene("gitPassword", true)) << "nobody asked for it";
    EXPECT_FALSE(gitSheet()->property("opened").toBool());
    EXPECT_TRUE(git_().step().isEmpty());
}

TEST_F(GitUiTest, aRenamedFileKeepsItsHistory) {
    ASSERT_NO_FATAL_FAILURE(start());
    ASSERT_NO_FATAL_FAILURE(begun());
    const QByteArray was = read(file("lecture.typ"));
    ASSERT_TRUE(QFile::rename(file("lecture.typ"), file("waves.typ")));
    write(file("waves.typ"), was + "\nMore.\n");
    git::Repo(file("").chopped(1)).commit({"lecture.typ", "waves.typ"}, "A better name", ann);
    git_().refresh();
    ASSERT_NO_FATAL_FAILURE(sheet());
    QMetaObject::invokeMethod(gitSheet(), "showHistory", Q_ARG(QVariant, "waves.typ"), Q_ARG(QVariant, true));
    ASSERT_TRUE(until([&] { return git_().commits().size() == 2; }));
    there("gitCommit_1");
    shot("git-history-renamed");
    press("gitCommit_0");
    EXPECT_TRUE(until([&] { return findInScene("gitCompareAbout", true)->property("text").toString().contains("lecture.typ"); }));
    EXPECT_TRUE(until([&] { return findInScene("gitCompareSum", true)->property("text").toString().contains("+2"); }))
            << findInScene("gitCompareSum", true)->property("text").toString().toStdString();
    press("gitBack");
    press("gitCommit_1");
    press("gitRestore");
    press("gitConfirmYes");
    EXPECT_TRUE(until([&] { return read(file("waves.typ")) == was; }));
    EXPECT_FALSE(QFile::exists(file("lecture.typ")));
}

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

TEST_F(GitUiTest, aNewFileIsIgnored) {
    ASSERT_NO_FATAL_FAILURE(start());
    ASSERT_NO_FATAL_FAILURE(begun());
    write(file("out/lecture.pdf"), "%PDF\n");
    git_().refresh();
    ASSERT_NO_FATAL_FAILURE(sheet());
    press("gitIgnore");
    ASSERT_TRUE(there("gitIgnoreKind"));
    EXPECT_TRUE(there("gitIgnoreFolder"));
    write(file("todo.md"), "changed meanwhile\n");
    git_().refresh();
    ASSERT_TRUE(until([&] { return git_().state().value("files").toList().size() == 2; }));
    EXPECT_TRUE(there("gitIgnoreKind")) << "the menu stays open";
    shot("git-ignore");
    press("gitIgnoreFile");
    EXPECT_TRUE(until([&] { return note().contains("lecture.pdf is ignored"); })) << note().toStdString();
    EXPECT_EQ(read(file(".gitignore")), "/out/lecture.pdf\n");
    EXPECT_TRUE(until([&] { return git_().state().value("files").toList().size() == 2; })) << ".gitignore itself and the changed text";
    ASSERT_TRUE(there("gitFile_.gitignore"));

    // All notes are never ignored with one
    write(file("more.md"), "x\n");
    git_().refresh();
    ASSERT_TRUE(there("gitFile_more.md"));
    const auto files = git_().state().value("files").toList();
    EXPECT_TRUE(std::any_of(files.begin(), files.end(), [](const QVariant& f) { return f.toMap().value("name") == "more.md" && f.toMap().value("suffix") == ""; }));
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

TEST_F(GitUiTest, theMarginShowsWhatIsNotCommitted) {
    ASSERT_NO_FATAL_FAILURE(start());
    // (with the line ends of Windows, which are no changes)
    write(file("a.txt"), "one\r\ntwo\r\nthree\r\nfour\r\nfive\r\nsix\r\n");
    ASSERT_NO_FATAL_FAILURE(begun());
    git::Repo repo(file("").chopped(1));
    repo.commit({"a.txt"}, "a", ann);
    // Changed before it is opened: a line changed, one removed, one added
    write(file("a.txt"), "one\r\nTWO\r\nthree\r\nfive\r\nsix\r\nseven\r\n");
    ASSERT_NO_FATAL_FAILURE(openText(file("a.txt")));
    EXPECT_TRUE(marked({"+1:1", "<3", "+5:1"}));
    EXPECT_EQ(changes().latest().value("added"), 2);

    // What is written is not saved first, then not committed
    findItem("textArea", true)->setProperty("cursorPosition", 0);
    key(Qt::Key_X);
    EXPECT_TRUE(marked({"+0:1!", "+1:1", "<3", "+5:1"}));
    shot("git-margin");
    ASSERT_TRUE(controller->save());
    EXPECT_TRUE(marked({"+0:2", "<3", "+5:1"}));

    // The change at its place: what the commit has there
    QMetaObject::invokeMethod(findItem("textEditor", true), "act", Q_ARG(QVariant, "peekChange"));
    there("textPeekUndo");
    EXPECT_EQ(changes().oldText(SourceChanges::Committed, 0), "one\ntwo");
    shot("git-margin-peek");
    press("textPeekUndo");
    EXPECT_TRUE(marked({"+0:2!", "<3", "+5:1"}));
    ASSERT_TRUE(controller->save());
    EXPECT_TRUE(marked({"<3", "+5:1"}));

    // Committed, here and by another program
    repo.commit({"a.txt"}, "b", ann);
    git_().refresh();
    EXPECT_TRUE(marked({}));
}

TEST_F(GitUiTest, theMarginKnowsTheRepositoryOfEachFile) {
    ASSERT_NO_FATAL_FAILURE(start());  // (the library is in none)
    for (const QString& folder: {home + "/project", file("nested")}) {
        write(folder + "/src/main.txt", "one\ntwo\n");
        write(folder + "/new.txt", "one\n");
        git::Repo repo = git::Repo::init(folder);
        repo.commit({"src/main.txt"}, "a", ann);
        write(folder + "/src/main.txt", "one\n2\n");
        ASSERT_NO_FATAL_FAILURE(openText(folder + "/src/main.txt"));
        EXPECT_TRUE(marked({"+1:1"}));
        EXPECT_FALSE(git_().active());
        repo.commit({"src/main.txt"}, "b", ann);
        git_().refresh();
        EXPECT_TRUE(marked({}));

        // One that is in no commit is compared with what it was
        ASSERT_NO_FATAL_FAILURE(openText(folder + "/new.txt"));
        ASSERT_TRUE(idle());
        EXPECT_FALSE(changes().hasCommitted());
        EXPECT_TRUE(marked({}));
    }
}

TEST_F(GitUiTest, aServerItsLoginAndAConflict) {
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

// The real keychain, and only when it is asked for: XQT_TEST_KEYCHAIN=1, in a session of its own (docs/features/git.md)
TEST(LoginStoreTest, theSystemsKeychain) {
    if (!qEnvironmentVariableIsSet("XQT_TEST_KEYCHAIN")) {
        GTEST_SKIP() << "writes into the keychain of whoever runs it (XQT_TEST_KEYCHAIN=1)";
    }
    const auto store = LoginStore::ofTheSystem();
    ASSERT_TRUE(store && store->available());
    const QString server = "https://xournal-qt-test.invalid:443";
    const auto read = [&] {
        std::optional<std::optional<git::Login>> answer;
        store->read(server, [&](const std::optional<git::Login>& login) { answer = login; });
        EXPECT_TRUE(test::waitFor([&] { return answer.has_value(); }, 10000));
        return answer.value_or(std::nullopt);
    };
    const auto problemOf = [&](const auto& call) {
        std::optional<QString> answer;
        call([&](const QString& problem) { answer = problem; });
        EXPECT_TRUE(test::waitFor([&] { return answer.has_value(); }, 10000));
        return answer.value_or("no answer");
    };
    const auto remove = [&](auto then) { store->remove(server, then); };
    EXPECT_EQ(problemOf(remove), "") << "nothing there is no problem";
    EXPECT_FALSE(read());
    const QString token = QStringLiteral("glpat-") + QString(200, u'x') + QStringLiteral("ä€ \"\\");
    EXPECT_EQ(problemOf([&](auto then) { store->write(server, {"me", "old"}, then); }), "");
    EXPECT_EQ(problemOf([&](auto then) { store->write(server, {"ann@example.org", token}, then); }), "");
    const auto login = read();
    ASSERT_TRUE(login);
    EXPECT_EQ(login->user, "ann@example.org");
    EXPECT_EQ(login->password, token);
    EXPECT_EQ(problemOf(remove), "");
    EXPECT_FALSE(read());
}
