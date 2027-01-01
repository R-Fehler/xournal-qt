// The exchange with a server (qt/docs/features/git.md): two devices, conflicts, logins, big files.
#include "GitServer.h"

using namespace xqt;
using git::Failure;
using git::Repo;

class GitSyncTest: public xqt::test::GitServerPlace {
protected:
    /// Ann's device has committed a file and pushed it, Bob's has it
    void twoDevices(const QByteArray& text = "1\n2\n3\n4\n5\n6\n7\n8\n9\n") {
        write(at("ann/a.md"), text);
        Repo repo = Repo::init(at("ann"));
        repo.setRemote(url());
        sync("ann", ann);
        clone("bob");
        ASSERT_EQ(read(at("bob/a.md")), text);
    }
    QByteArray requests() const { return read(at("server/requests")); }
};

TEST_F(GitSyncTest, aRepositoryBegunHereGoesToAnEmptyServer) {
    write(at("ann/a.md"), "one\n");
    write(at("ann/b.md"), "two\n");
    Repo repo = Repo::init(at("ann"));
    repo.commit({"a.md"}, "1", ann);
    repo.commit({"b.md"}, "2", ann);
    EXPECT_EQ(repo.state().ahead, 0) << "no server: nothing waits";
    repo.setRemote(url());
    EXPECT_EQ(repo.state().ahead, 2);
    EXPECT_EQ(sync("ann", ann).sent, 2);
    EXPECT_EQ(git(at("server/r.git"), {"log", "--format=%s %an"}), "2 Ann\n1 Ann");
    const auto s = repo.state();
    EXPECT_EQ(s.ahead, 0);
    EXPECT_FALSE(s.canUndo) << "it is on the server";
    EXPECT_TRUE(repo.log({}, 1).front().pushed);
    EXPECT_EQ(git(at("ann"), {"status", "-sb"}), "## main...origin/main") << "git follows the same branch";
    EXPECT_EQ(sync("ann", ann).sent, 0);
}

TEST_F(GitSyncTest, aRepositoryBegunHereAndOneWithAReadmeBecomeOne) {
    git(root, {"init", "-q", "-b", "trunk", "there"});
    write(at("there/README.md"), "hello\n");
    git(at("there"), {"add", "."});
    git(at("there"), {"commit", "-qm", "Initial commit"});
    git(at("there"), {"push", "-q", at("server/r.git"), "trunk"});
    git(at("server/r.git"), {"symbolic-ref", "HEAD", "refs/heads/trunk"});
    write(at("ann/a.md"), "one\n");
    Repo repo = Repo::init(at("ann"));
    repo.setRemote(url());
    sync("ann", ann);
    EXPECT_EQ(read(at("ann/README.md")), "hello\n");
    EXPECT_EQ(repo.state().branch, "trunk") << "as the server's";
    EXPECT_EQ(git(at("server/r.git"), {"ls-tree", "--name-only", "trunk"}), "README.md\na.md");
}

TEST_F(GitSyncTest, twoDevicesExchangeTheirChanges) {
    ASSERT_NO_FATAL_FAILURE(twoDevices());
    write(at("bob/b.md"), "bob\n");
    QFile::remove(at("bob/a.md"));
    EXPECT_EQ(sync("bob", bob).sent, 1);
    const auto got = sync("ann", ann);
    EXPECT_EQ(got.received, 1);
    EXPECT_TRUE(got.files);
    EXPECT_EQ(read(at("ann/b.md")), "bob\n");
    EXPECT_FALSE(QFile::exists(at("ann/a.md")));
}

TEST_F(GitSyncTest, whatIsNewIsSeenWithoutChangingAnything) {
    Repo repo = Repo::init(at("ann"));
    write(at("ann/a.md"), "one\n");
    repo.setRemote(url());
    {
        Net net(url());
        EXPECT_EQ(repo.lookForNews(net.network), 0) << "the server is empty";
    }
    sync("ann", ann);
    clone("bob");
    write(at("bob/a.md"), "two\n");
    sync("bob", bob);
    write(at("ann/a.md"), "mine\n");
    const QString head = repo.state().head;
    EXPECT_EQ(repo.state().behind, 0);
    Net net(url());
    EXPECT_EQ(repo.lookForNews(net.network), 1);
    const auto s = repo.state();
    EXPECT_EQ(s.behind, 1);
    EXPECT_EQ(s.head, head);
    EXPECT_EQ(read(at("ann/a.md")), "mine\n");
    EXPECT_EQ(changed(repo), QStringList{"M a.md"});
}

TEST_F(GitSyncTest, differentPlacesAreMerged) {
    ASSERT_NO_FATAL_FAILURE(twoDevices());
    write(at("ann/a.md"), "one\n2\n3\n4\n5\n6\n7\n8\n9\n");
    write(at("bob/a.md"), "1\n2\n3\n4\n5\n6\n7\n8\nnine\n");
    sync("bob", bob);
    write(at("ann/open.md"), "not yet\n");
    Repo repo(at("ann"));
    repo.commit({"a.md"}, "top", ann);
    Net net(url());
    EXPECT_EQ(repo.pull(net.network, ann).conflicts, 0);
    repo.push(net.network);
    EXPECT_EQ(read(at("ann/a.md")), "one\n2\n3\n4\n5\n6\n7\n8\nnine\n");
    EXPECT_EQ(changed(repo), QStringList{"+ open.md"}) << "not ticked: as it was";
    EXPECT_TRUE(repo.log({}, 1).front().merge);
    EXPECT_EQ(git(at("ann"), {"fsck", "--strict"}), "");
}

TEST_F(GitSyncTest, samePlacesAreChosenOneByOne) {
    ASSERT_NO_FATAL_FAILURE(twoDevices());
    write(at("ann/a.md"), "one\n2\n3\n4\n5\n6\n7\n8\n9a\n");
    write(at("bob/a.md"), "eins\n2\n3\n4\nfive\n6\n7\n8\n9b\n");
    sync("bob", bob);
    EXPECT_EQ(sync("ann", ann).conflicts, 1);
    EXPECT_EQ(read(at("ann/a.md")), "one\n2\n3\n4\n5\n6\n7\n8\n9a\n") << "nothing was touched";
    Repo repo(at("ann"));
    auto s = repo.state();
    EXPECT_EQ(changed(repo), QStringList{});
    ASSERT_EQ(s.conflicts.size(), 1u);
    EXPECT_TRUE(s.conflicts[0].isText);
    EXPECT_FALSE(s.conflicts[0].chosen);

    const auto pieces = repo.piecesOf("a.md");
    ASSERT_EQ(pieces.size(), 3u);
    EXPECT_EQ(pieces[0].mine, "one\n");
    EXPECT_EQ(pieces[0].theirs, "eins\n");
    EXPECT_EQ(pieces[1].same, "2\n3\n4\nfive\n6\n7\n8\n") << "theirs alone: taken";
    EXPECT_EQ(pieces[2].mine, "9a\n");

    EXPECT_EQ(repo.finishMerge(ann).conflicts, 1) << "not before it is chosen";
    repo.choose("a.md", QByteArray("one\n2\n3\n4\nfive\n6\n7\n8\n9a\n9b\n"));
    EXPECT_TRUE(repo.state().conflicts[0].chosen);
    // One works on meanwhile: the choice stays for a file that is as it was
    write(at("ann/c.md"), "more\n");
    repo.commit({"c.md"}, "more", ann);
    EXPECT_TRUE(Repo(at("ann")).state().conflicts[0].chosen);
    EXPECT_EQ(repo.finishMerge(ann).conflicts, 0);
    EXPECT_EQ(read(at("ann/a.md")), "one\n2\n3\n4\nfive\n6\n7\n8\n9a\n9b\n");
    Net net(url());
    repo.push(net.network);
    sync("bob", bob);
    EXPECT_EQ(read(at("bob/a.md")), read(at("ann/a.md")));
    EXPECT_FALSE(QFile::exists(at("ann/.git/xournal-qt-merge.json")));
}

TEST_F(GitSyncTest, aChoiceForAVersionThatChangedSinceIsAskedAgain) {
    ASSERT_NO_FATAL_FAILURE(twoDevices("x\n"));
    write(at("ann/a.md"), "a\n");
    write(at("bob/a.md"), "b\n");
    sync("bob", bob);
    sync("ann", ann);
    Repo repo(at("ann"));
    repo.choose("a.md", true);
    EXPECT_TRUE(repo.state().conflicts[0].chosen);
    write(at("bob/a.md"), "b2\n");
    sync("bob", bob);
    EXPECT_EQ(sync("ann", ann).conflicts, 1);
    repo.choose("a.md", true);
    repo.finishMerge(ann);
    EXPECT_EQ(read(at("ann/a.md")), "b2\n");
}

TEST_F(GitSyncTest, otherFilesAreChosenAsAWhole) {
    ASSERT_NO_FATAL_FAILURE(twoDevices());
    const QByteArray start("\x1f\x8b\0\0", 4);
    write(at("ann/n.xopp"), start + "0");
    write(at("ann/gone.md"), "0\n");
    sync("ann", ann);
    sync("bob", bob);
    write(at("ann/n.xopp"), start + "ann");
    write(at("bob/n.xopp"), start + "bob");
    QFile::remove(at("ann/gone.md"));
    write(at("bob/gone.md"), "still needed\n");
    sync("bob", bob);
    EXPECT_EQ(sync("ann", ann).conflicts, 2);
    Repo repo(at("ann"));
    const auto conflicts = repo.state().conflicts;
    ASSERT_EQ(conflicts.size(), 2u);
    EXPECT_EQ(conflicts[0].path, "gone.md");
    EXPECT_TRUE(conflicts[0].hereGone);
    EXPECT_FALSE(conflicts[1].isText);
    EXPECT_EQ(repo.sideOf("n.xopp", true), start + "bob");
    EXPECT_EQ(repo.sideOf("gone.md", false), std::nullopt);
    repo.choose("n.xopp", true);
    repo.choose("gone.md", false);
    EXPECT_EQ(repo.finishMerge(ann).conflicts, 0);
    EXPECT_EQ(read(at("ann/n.xopp")), start + "bob");
    EXPECT_FALSE(QFile::exists(at("ann/gone.md")));
    EXPECT_EQ(changed(repo), QStringList{});
}

TEST_F(GitSyncTest, whatIsNotCommittedIsNeverOverwritten) {
    ASSERT_NO_FATAL_FAILURE(twoDevices());
    write(at("bob/a.md"), "bob\n");
    write(at("bob/new.md"), "bob's\n");
    sync("bob", bob);
    write(at("ann/a.md"), "ann, not committed\n");
    write(at("ann/new.md"), "ann's\n");
    Repo repo(at("ann"));
    Net net(url());
    const QString says = failure([&] { repo.pull(net.network, ann); });
    EXPECT_TRUE(says.contains("a.md") && says.contains("new.md")) << says.toStdString();
    EXPECT_EQ(read(at("ann/a.md")), "ann, not committed\n");
    EXPECT_EQ(read(at("ann/new.md")), "ann's\n");
    EXPECT_EQ(repo.state().behind, 1);
}

TEST_F(GitSyncTest, theServerIsNotOverwritten) {
    ASSERT_NO_FATAL_FAILURE(twoDevices());
    write(at("bob/b.md"), "b\n");
    sync("bob", bob);
    Repo repo(at("ann"));
    write(at("ann/c.md"), "c\n");
    repo.commit({"c.md"}, "c", ann);
    Net net(url());
    try {
        repo.push(net.network);
        FAIL();
    } catch (const Failure& e) {
        EXPECT_EQ(e.kind, Failure::Kind::Behind) << e.what();
    }
    repo.pull(net.network, ann);
    EXPECT_EQ(repo.push(net.network).sent, 2) << "the commit and the merge";
}

TEST_F(GitSyncTest, logins) {
    ASSERT_NO_FATAL_FAILURE(twoDevices());
    Repo repo(at("ann"));
    const auto pull = [&](const QUrl& at, git::Login login) {
        repo.setRemote(at);
        Net net(at, std::move(login));
        try {
            repo.pull(net.network, ann);
            return std::string("fine");
        } catch (const Failure& e) {
            return (e.kind == Failure::Kind::Login ? "login: " : e.kind == Failure::Kind::Network ? "network: " : "other: ") + std::string(e.what());
        }
    };
    EXPECT_EQ(pull(url(), {"me", "secret"}), "fine");
    EXPECT_EQ(pull(url(), {}), "login: 127.0.0.1 asks for a login.");
    EXPECT_EQ(pull(url(), {"me", "wrong"}), "login: 127.0.0.1 refused this login.");
    EXPECT_EQ(pull(url("none.git"), {"me", "secret"}).substr(0, 7), "login: ") << "not there, or not to be seen";
    EXPECT_EQ(pull(QUrl("http://127.0.0.1:1/r.git"), {"me", "secret"}).substr(0, 9), "network: ");
    EXPECT_EQ(pull(url("old/r.git"), {"me", "secret"}), "fine") << "renamed on the same server";

    // To another server the login does not go
    QFile::remove(at("server/requests"));
    EXPECT_EQ(pull(url("away/r.git"), {"me", "secret"}).substr(0, 7), "other: ");
    EXPECT_EQ(requests(), "GET /away/r.git/info/refs login\n");
    // … and not without encryption (192.0.2.1 is nobody's)
    EXPECT_TRUE(QString::fromStdString(pull(QUrl("http://192.0.2.1/r.git"), {"me", "secret"})).contains("https://"));
    EXPECT_FALSE(read(at("ann/.git/config")).contains("secret"));
}

TEST_F(GitSyncTest, aLoginInTheAddressIsNotKept) {
    Repo repo = Repo::init(at("ann"));
    QUrl with = url();
    with.setUserInfo("me:secret");
    repo.setRemote(with);
    EXPECT_FALSE(read(at("ann/.git/config")).contains("secret"));
    Net net(with);
    Repo::clone(with, at("bob"), net.network);
    EXPECT_FALSE(read(at("bob/.git/config")).contains("secret"));
}

TEST_F(GitSyncTest, anExchangeIsStopped) {
    ASSERT_NO_FATAL_FAILURE(twoDevices());
    Repo repo(at("ann"));
    Net net(url());
    net.stop = true;
    try {
        repo.pull(net.network, ann);
        FAIL();
    } catch (const Failure& e) {
        EXPECT_EQ(e.kind, Failure::Kind::Cancelled) << e.what();
    }
}

TEST_F(GitSyncTest, bigFilesGoToTheirStoreAndComeFromIt) {
    const QByteArray one = QByteArray("%PDF \0\1", 7) + QByteArray(6'000'000, 'x'), two = one + "ann";
    write(at("ann/a.pdf"), one);
    Repo repo = Repo::init(at("ann"));
    repo.useLfs();
    repo.setRemote(url());
    sync("ann", ann);
    EXPECT_EQ(QDir(at("server/lfs")).entryList(QDir::Files).size(), 1);
    EXPECT_LT(git(at("server/r.git"), {"cat-file", "-s", "main:a.pdf"}).toInt(), 200) << "in git only the pointer";
    EXPECT_FALSE(requests().contains("/store/" + QByteArray("x"))) << requests().toStdString();
    clone("bob");
    EXPECT_EQ(read(at("bob/a.pdf")), one);
    EXPECT_EQ(changed(Repo(at("bob"))), QStringList{});
    if (hasLfs()) {
        EXPECT_EQ(git(at("bob"), {"lfs", "fsck"}), "Git LFS fsck OK");
    }
    write(at("ann/a.pdf"), two);
    sync("ann", ann);
    sync("bob", bob);
    EXPECT_EQ(read(at("bob/a.pdf")), two);

    // Changed on both: chosen as a whole, not merged as the text a pointer is
    write(at("ann/a.pdf"), one + "A");
    write(at("bob/a.pdf"), one + "B");
    sync("bob", bob);
    EXPECT_EQ(sync("ann", ann).conflicts, 1);
    EXPECT_FALSE(repo.state().conflicts[0].isText);
    EXPECT_NE(failure([&] { repo.sideOf("a.pdf", true); }), "") << "it is on the server only";
    Net net(url());
    EXPECT_EQ(repo.sideOf("a.pdf", true), one + "B");
    repo.choose("a.pdf", true);
    EXPECT_EQ(repo.finishMerge(ann).missing, 0);
    EXPECT_EQ(read(at("ann/a.pdf")), one + "B");

    // One the server lost: a clone has the pointer, and says so
    for (const QString& f: QDir(at("server/lfs")).entryList(QDir::Files)) {
        QFile::remove(at("server/lfs/" + f));
    }
    Net again(url());
    EXPECT_EQ(Repo::clone(url(), at("eve"), again.network), 1);
    EXPECT_TRUE(read(at("eve/a.pdf")).startsWith("version https://git-lfs"));
    EXPECT_EQ(changed(Repo(at("eve"))), QStringList{});
}

#ifdef Q_OS_LINUX
namespace {
/// How many megabytes more than before it `f` needed at its worst
template <typename F>
int megabytesOf(F&& f) {
    const auto of = [](const QByteArray& name) {
        QFile status("/proc/self/status");
        const QByteArray all = status.open(QIODevice::ReadOnly) ? status.readAll() : QByteArray();
        return all.mid(all.indexOf(name) + name.size()).trimmed().split(' ').front().toInt() / 1024;
    };
    QFile forget("/proc/self/clear_refs");
    if (!forget.open(QIODevice::WriteOnly) || forget.write("5") != 1) {
        return -1;
    }
    forget.close();
    const int before = of("VmRSS:");
    f();
    return of("VmHWM:") - before;
}
}  // namespace

TEST_F(GitSyncTest, bigFilesAreNeverInMemoryAsAWhole) {
    constexpr int SIZE = 96, LITTLE = 24;  // megabytes
    const auto big = [](const QString& file, char first) {
        write(file, QByteArray(1, first));
        ASSERT_TRUE(QFile::resize(file, SIZE * 1024LL * 1024));
    };
    if (megabytesOf([] {}) < 0) {
        GTEST_SKIP() << "the system does not say how much memory was needed";
    }
    Repo repo = Repo::init(at("ann"));
    repo.useLfs();
    repo.setRemote(url());
    big(at("ann/a.pdf"), '1');
    QString first;
    EXPECT_LT(megabytesOf([&] { first = repo.commit({".gitattributes", "a.pdf"}, "1", ann); }), LITTLE) << "a commit";
    EXPECT_LT(megabytesOf([&] { sync("ann", ann); }), LITTLE) << "sent";
    EXPECT_LT(megabytesOf([&] { clone("bob"); }), LITTLE) << "received";
    EXPECT_EQ(QFileInfo(at("bob/a.pdf")).size(), SIZE * 1024LL * 1024);
    // Of the same length, so only what is in it can tell
    big(at("ann/a.pdf"), '2');
    EXPECT_LT(megabytesOf([&] { EXPECT_EQ(changed(repo), QStringList{"M a.pdf"}); }), LITTLE) << "looked at";
    repo.commit({"a.pdf"}, "2", ann);
    EXPECT_LT(megabytesOf([&] { repo.restore(first, "a.pdf"); }), LITTLE) << "an old version";
    QFile file(at("ann/a.pdf"));
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    EXPECT_EQ(file.read(1), "1");
    file.close();
    EXPECT_LT(megabytesOf([&] { repo.discard({"a.pdf"}); }), LITTLE) << "discarded";
    EXPECT_EQ(changed(repo), QStringList{});
}
#endif

TEST_F(GitSyncTest, anotherStoreForBigFilesDoesNotGetTheLogin) {
    write(at("ann/a.pdf"), "%PDF");
    write(at("ann/.lfsconfig"), "[lfs]\n\turl = http://localhost:" + QByteArray::number(server.port) + "/r.git/info/lfs\n");
    Repo repo = Repo::init(at("ann"));
    repo.useLfs();
    repo.setRemote(url());
    EXPECT_NE(failure([&] { sync("ann", ann); }), "");
    EXPECT_TRUE(requests().contains("POST /r.git/info/lfs/objects/batch -\n")) << requests().toStdString();
}

TEST_F(GitSyncTest, aBranchOfTheServer) {
    ASSERT_NO_FATAL_FAILURE(twoDevices());
    Repo there(at("bob"));
    there.createBranch("try");
    write(at("bob/a.md"), "try\n");
    sync("bob", bob);
    Repo repo(at("ann"));
    sync("ann", ann);
    const auto all = repo.branches();
    ASSERT_EQ(all.size(), 2u);
    EXPECT_EQ(all[1].name, "try");
    EXPECT_TRUE(all[1].onlyThere);
    repo.switchTo("try");
    EXPECT_EQ(read(at("ann/a.md")), "try\n");
    write(at("ann/a.md"), "try again\n");
    EXPECT_EQ(sync("ann", ann).sent, 1);
    EXPECT_EQ(git(at("server/r.git"), {"show", "try:a.md"}), "try again");
    EXPECT_NE(git(at("server/r.git"), {"show", "main:a.md"}), "try again");
}
