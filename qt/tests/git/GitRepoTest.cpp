// A repository on this computer (qt/docs/features/git.md): commits, history, old versions, taking back, branches.
#include "GitServer.h"

using namespace xqt;
using git::Repo;
using Kind = git::FileChange::Kind;

using GitRepoTest = xqt::test::GitPlace;

TEST_F(GitRepoTest, aFolderBecomesARepositoryAndItsFilesAreCommitted) {
    write(at("lib/a.md"), "one\n");
    write(at("lib/sub/b.txt"), "two\n");
    EXPECT_EQ(Repo::find(at("lib")), "");
    Repo repo = Repo::init(at("lib"));
    EXPECT_EQ(Repo::find(at("lib/sub")), at("lib")) << "from a folder in it, too";
    auto s = repo.state();
    EXPECT_EQ(s.branch, "main");
    EXPECT_EQ(s.head, "");
    EXPECT_FALSE(s.canUndo);
    EXPECT_EQ(changed(repo), (QStringList{"+ a.md", "+ sub/b.txt"}));
    EXPECT_TRUE(repo.log({}, 10).empty());

    // Only what is asked for
    repo.commit({"a.md"}, "First\n\nWith a text", ann);
    EXPECT_EQ(changed(repo), QStringList{"+ sub/b.txt"});
    repo.commit({"sub/b.txt"}, "Second", bob);
    EXPECT_EQ(changed(repo), QStringList{});
    const auto log = repo.log({}, 10);
    ASSERT_EQ(log.size(), 2u);
    EXPECT_EQ(log[0].title, "Second");
    EXPECT_EQ(log[0].author.name, "Bob");
    EXPECT_EQ(log[1].title, "First");
    EXPECT_EQ(log[1].text, "With a text");
    EXPECT_FALSE(log[1].pushed);
    EXPECT_EQ(repo.changesOf(log[0].id), (std::vector<git::FileChange>{{"sub/b.txt", Kind::New}}));
    EXPECT_EQ(repo.log("a.md", 10).size(), 1u);
    EXPECT_EQ(repo.log("sub", 10).size(), 1u) << "a folder's";
    EXPECT_EQ(repo.log({}, 1, 1).front().title, "First") << "the next ones";
    if (hasGit()) {
        EXPECT_EQ(git(at("lib"), {"status", "--porcelain"}), "");
        EXPECT_EQ(git(at("lib"), {"fsck", "--strict"}), "");
    }
}

TEST_F(GitRepoTest, aCommitNeedsAMessageAndAPersonAndSomethingNew) {
    Repo repo = Repo::init(at("lib"));
    write(at("lib/a.md"), "one\n");
    EXPECT_NE(failure([&] { repo.commit({"a.md"}, " ", ann); }), "");
    EXPECT_NE(failure([&] { repo.commit({"a.md"}, "x", {"Ann", ""}); }), "");
    repo.commit({"a.md"}, "x", ann);
    EXPECT_NE(failure([&] { repo.commit({"a.md"}, "x", ann); }), "");
    EXPECT_EQ(repo.log({}, 10).size(), 1u);
}

TEST_F(GitRepoTest, whatWasAddedForACommitElsewhereStaysSo) {
    if (!hasGit()) GTEST_SKIP();
    Repo repo = Repo::init(at("lib"));
    write(at("lib/a.md"), "one\n");
    write(at("lib/b.md"), "two\n");
    git(at("lib"), {"add", "b.md"});
    repo.commit({"a.md"}, "only a", ann);
    EXPECT_EQ(git(at("lib"), {"status", "--porcelain"}), "A  b.md");
    EXPECT_EQ(repo.changesOf("HEAD").size(), 1u);
}

TEST_F(GitRepoTest, oldVersionsAreReadAndPutBack) {
    Repo repo = Repo::init(at("lib"));
    write(at("lib/a.md"), "one\n");
    const QString first = repo.commit({"a.md"}, "1", ann);
    write(at("lib/a.md"), "two\n");
    write(at("lib/b.md"), "b\n");
    const QString second = repo.commit({"a.md", "b.md"}, "2", ann);
    QFile::remove(at("lib/b.md"));
    EXPECT_EQ(changed(repo), QStringList{"- b.md"});
    repo.commit({"b.md"}, "3", ann);

    EXPECT_EQ(repo.fileAt(first, "a.md"), "one\n");
    EXPECT_EQ(repo.fileAt(second + "^", "a.md"), "one\n");
    EXPECT_EQ(repo.fileAt(first, "b.md"), std::nullopt);
    EXPECT_EQ(repo.fileAt(first + "^", "a.md"), std::nullopt) << "before the first commit";
    EXPECT_EQ(repo.changesOf("HEAD"), (std::vector<git::FileChange>{{"b.md", Kind::Deleted}}));

    repo.restore(first, "a.md");
    repo.restore(second, "b.md");
    EXPECT_EQ(read(at("lib/a.md")), "one\n");
    EXPECT_EQ(changed(repo), (QStringList{"M a.md", "+ b.md"})) << "to be committed";
}

TEST_F(GitRepoTest, changesAreDiscarded) {
    Repo repo = Repo::init(at("lib"));
    write(at("lib/a.md"), "one\n");
    write(at("lib/b[1].md"), "b\n");
    repo.commit({"a.md", "b[1].md"}, "1", ann);
    write(at("lib/a.md"), "two\n");
    QFile::remove(at("lib/b[1].md"));
    write(at("lib/new.md"), "n\n");
    EXPECT_EQ(repo.discard({"b[1].md", "new.md"}), QStringList{"new.md"}) << "a new file is left to the caller";
    EXPECT_EQ(read(at("lib/b[1].md")), "b\n");
    EXPECT_EQ(read(at("lib/a.md")), "two\n") << "not asked for";
    repo.discard({"a.md"});
    EXPECT_EQ(changed(repo), QStringList{"+ new.md"});
}

TEST_F(GitRepoTest, aCommitIsReverted) {
    Repo repo = Repo::init(at("lib"));
    write(at("lib/a.md"), "1\n2\n3\n4\n5\n6\n7\n8\n");
    const QString first = repo.commit({"a.md"}, "1", ann);
    write(at("lib/a.md"), "one\n2\n3\n4\n5\n6\n7\n8\n");
    const QString second = repo.commit({"a.md"}, "top", ann);
    write(at("lib/a.md"), "one\n2\n3\n4\n5\n6\n7\neight\n");
    const QString third = repo.commit({"a.md"}, "bottom", ann);
    repo.revert(second, bob);
    EXPECT_EQ(read(at("lib/a.md")), "1\n2\n3\n4\n5\n6\n7\neight\n");
    EXPECT_EQ(repo.log({}, 1).front().title, "Revert \"top\"");
    EXPECT_EQ(changed(repo), QStringList{});
    EXPECT_NE(failure([&] { repo.revert(first, bob); }), "");
    EXPECT_NE(failure([&] { repo.revert(second, bob); }), "") << "nothing of it is left";

    // Not over what is not committed
    write(at("lib/a.md"), "mine\n");
    EXPECT_TRUE(failure([&] { repo.revert(third, bob); }).contains("a.md"));
    EXPECT_EQ(read(at("lib/a.md")), "mine\n");
}

TEST_F(GitRepoTest, theLastCommitIsUndone) {
    Repo repo = Repo::init(at("lib"));
    write(at("lib/a.md"), "one\n");
    repo.commit({"a.md"}, "1", ann);
    EXPECT_NE(failure([&] { repo.undoLast(); }), "") << "the first one";
    write(at("lib/a.md"), "two\n");
    write(at("lib/b.md"), "b\n");
    repo.commit({"a.md", "b.md"}, "2", ann);
    EXPECT_TRUE(repo.state().canUndo);
    repo.undoLast();
    EXPECT_EQ(read(at("lib/a.md")), "two\n");
    EXPECT_EQ(changed(repo), (QStringList{"M a.md", "+ b.md"}));
}

TEST_F(GitRepoTest, branches) {
    Repo repo = Repo::init(at("lib"));
    EXPECT_NE(failure([&] { repo.createBranch("x"); }), "") << "nothing committed yet";
    write(at("lib/a.md"), "one\n");
    repo.commit({"a.md"}, "1", ann);
    repo.createBranch("try");
    EXPECT_EQ(repo.state().branch, "try");
    EXPECT_NE(failure([&] { repo.createBranch("try"); }), "");
    EXPECT_NE(failure([&] { repo.createBranch("a..b"); }), "");
    write(at("lib/a.md"), "two\n");
    repo.commit({"a.md"}, "2", ann);
    write(at("lib/new.md"), "n\n");
    repo.switchTo("main");
    EXPECT_EQ(read(at("lib/a.md")), "one\n");
    EXPECT_EQ(changed(repo), QStringList{"+ new.md"}) << "what is not committed comes along";
    write(at("lib/a.md"), "mine\n");
    EXPECT_TRUE(failure([&] { repo.switchTo("try"); }).contains("a.md"));
    EXPECT_EQ(repo.state().branch, "main");
    EXPECT_EQ(read(at("lib/a.md")), "mine\n");
}

TEST_F(GitRepoTest, aMergeBegunElsewhereIsLeftAlone) {
    if (!hasGit()) GTEST_SKIP();
    Repo repo = Repo::init(at("lib"));
    write(at("lib/a.md"), "one\n");
    repo.commit({"a.md"}, "1", ann);
    git(at("lib"), {"checkout", "-q", "-b", "x"});
    write(at("lib/a.md"), "x\n");
    repo.commit({"a.md"}, "x", ann);
    git(at("lib"), {"checkout", "-q", "main"});
    write(at("lib/a.md"), "y\n");
    repo.commit({"a.md"}, "y", ann);
    git(at("lib"), {"merge", "x"});
    EXPECT_NE(repo.state().busy, "");
    const QByteArray before = read(at("lib/a.md"));
    for (const auto& act: std::vector<std::function<void()>>{[&] { repo.commit({"a.md"}, "z", ann); }, [&] { repo.discard({"a.md"}); },
                                                             [&] { repo.switchTo("x"); }, [&] { repo.restore("x", "a.md"); }}) {
        EXPECT_NE(failure(act), "");
    }
    EXPECT_EQ(read(at("lib/a.md")), before);
}

TEST_F(GitRepoTest, filesOfAnotherProgramAreNotCommitted) {
    Repo repo = Repo::init(at("lib"));
    write(at("lib/.gitattributes"), "*.key filter=git-crypt diff=git-crypt\n");
    write(at("lib/a.key"), "secret\n");
    EXPECT_TRUE(failure([&] { repo.commit({".gitattributes", "a.key"}, "x", ann); }).contains("git-crypt"));
    EXPECT_TRUE(repo.log({}, 1).empty());
    repo.commit({".gitattributes"}, "x", ann);
}

TEST_F(GitRepoTest, bigFilesArePointersAsGitLfsMakesThem) {
    Repo repo = Repo::init(at("lib"));
    repo.useLfs();
    repo.useLfs();
    EXPECT_EQ(read(at("lib/.gitattributes")).count("*.pdf "), 1);
    EXPECT_TRUE(repo.state().lfs);
    const QByteArray one = QByteArray("%PDF-1 \0\1", 9) + QByteArray(300'000, 'x'), two = one + "more";
    write(at("lib/a.pdf"), one);
    write(at("lib/empty.pdf"), "");
    const QString first = repo.commit({".gitattributes", "a.pdf", "empty.pdf"}, "1", ann);
    EXPECT_EQ(changed(repo), QStringList{});
    write(at("lib/a.pdf"), two);
    EXPECT_EQ(changed(repo), QStringList{"M a.pdf"});
    repo.commit({"a.pdf"}, "2", ann);
    EXPECT_EQ(repo.fileAt(first, "a.pdf"), one);
    repo.restore(first, "a.pdf");
    EXPECT_EQ(read(at("lib/a.pdf")), one);
    repo.discard({"a.pdf"});
    EXPECT_EQ(read(at("lib/a.pdf")), two);
    if (hasGit() && hasLfs()) {
        EXPECT_TRUE(git(at("lib"), {"show", "HEAD:a.pdf"}).startsWith("version https://git-lfs"));
        EXPECT_EQ(git(at("lib"), {"lfs", "fsck"}), "Git LFS fsck OK");
        git(at("lib"), {"lfs", "install", "--local"});
        EXPECT_EQ(git(at("lib"), {"status", "--porcelain"}), "");
    }
}

TEST(GitLfsTest, pointers) {
    const git::lfs::Pointer p{QByteArray(64, 'a'), 12345};
    EXPECT_EQ(git::lfs::read(git::lfs::write(p)), p);
    for (const QByteArray& no: {QByteArray("hello"), QByteArray(), git::lfs::write({QByteArray(63, 'a'), 1}), git::lfs::write({QByteArray(64, 'g'), 1}),
                                git::lfs::write({"../../" + QByteArray(58, 'a'), 1}), git::lfs::write(p) + QByteArray(2000, 'x')}) {
        EXPECT_FALSE(git::lfs::read(no)) << no.toStdString();
    }
}

TEST(GitAddressTest, sshAddressesAsHttps) {
    EXPECT_EQ(Repo::asHttps("git@github.com:me/notes.git").toString(), "https://github.com/me/notes.git");
    EXPECT_EQ(Repo::asHttps("ssh://git@example.org:2222/me/notes").toString(), "https://example.org/me/notes");
    EXPECT_EQ(Repo::asHttps("https://example.org/me/notes.git").toString(), "https://example.org/me/notes.git");
    EXPECT_EQ(Repo::asHttps("http://localhost:80/x").toString(), "http://localhost:80/x");
    EXPECT_EQ(Repo::asHttps("/home/me/r.git").toString(), "/home/me/r.git");
}
