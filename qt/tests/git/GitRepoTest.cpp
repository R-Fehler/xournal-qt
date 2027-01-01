// A repository on this computer (qt/docs/features/git.md): commits, history, old versions, taking back, branches.
#include <QDirIterator>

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

TEST_F(GitRepoTest, aFileIsFollowedToItsEarlierNames) {
    Repo repo = Repo::init(at("lib"));
    QByteArray text;
    for (int i = 0; i < 30; ++i) {
        text += "line " + QByteArray::number(i) + " of the lecture\n";
    }
    write(at("lib/old.typ"), text);
    write(at("lib/other.md"), "something else\n");
    repo.commit({"old.typ", "other.md"}, "written", ann);
    write(at("lib/old.typ"), text + "more\n");
    const QString more = repo.commit({"old.typ"}, "more", ann);
    // Renamed and changed in one commit, with no help of "git mv"
    QFile::remove(at("lib/old.typ"));
    write(at("lib/sub/new.typ"), "a new beginning\n" + text + "more\n");
    const QString renamed = repo.commit({"old.typ", "sub/new.typ"}, "renamed", ann);
    write(at("lib/other.md"), "x\n");
    repo.commit({"other.md"}, "not this one", ann);
    write(at("lib/sub/new.typ"), text);
    repo.commit({"sub/new.typ"}, "shorter", ann);

    const auto names = [&](const QString& path, int most = 10, int skip = 0) {
        QStringList list;
        for (const auto& c: repo.log(path, most, skip)) {
            list << c.title + ": " + c.path;
        }
        return list;
    };
    const QStringList all{"shorter: sub/new.typ", "renamed: sub/new.typ", "more: old.typ", "written: old.typ"};
    EXPECT_EQ(names("sub/new.typ"), all);
    EXPECT_EQ(names("sub/new.typ", 2, 2), all.mid(2)) << "page by page";
    EXPECT_EQ(names("sub"), (QStringList{"shorter: sub", "renamed: sub"})) << "a folder is not followed";
    EXPECT_EQ(repo.changesOf(renamed), (std::vector<git::FileChange>{{"sub/new.typ", Kind::Renamed, "old.typ"}}));
    EXPECT_EQ(repo.nameBefore(renamed, "sub/new.typ"), "old.typ");
    EXPECT_EQ(repo.nameBefore(more, "old.typ"), "old.typ");
    if (hasGit()) {
        EXPECT_EQ(git(at("lib"), {"log", "--follow", "--format=%s", "--", "sub/new.typ"}), "shorter\nrenamed\nmore\nwritten") << "as git finds them";
    }

    // An old version under the name of today
    repo.restore(more, "old.typ", "sub/new.typ");
    EXPECT_EQ(read(at("lib/sub/new.typ")), text + "more\n");
    EXPECT_FALSE(QFile::exists(at("lib/old.typ")));

    // Renamed again, and not committed yet
    ASSERT_TRUE(QFile::rename(at("lib/sub/new.typ"), at("lib/newer.typ")));
    EXPECT_EQ(names("newer.typ"), all);
    write(at("lib/unlike.typ"), "nothing of it\n");
    EXPECT_EQ(names("unlike.typ"), QStringList());
}

TEST_F(GitRepoTest, aFileIsFollowedBesideAMerge) {
    if (!hasGit()) {
        GTEST_SKIP() << "needs the program git";
    }
    Repo repo = Repo::init(at("lib"));
    const QByteArray text = "one\ntwo\nthree\nfour\nfive\nsix\nseven\neight\n";
    write(at("lib/old.md"), text);
    repo.commit({"old.md"}, "begun", ann);
    git(at("lib"), {"branch", "-M", "main"});
    git(at("lib"), {"checkout", "-q", "-b", "side"});
    write(at("lib/old.md"), text + "nine\n");
    git(at("lib"), {"commit", "-qam", "on the side, by its old name"});
    git(at("lib"), {"checkout", "-q", "main"});
    git(at("lib"), {"mv", "old.md", "new.md"});
    git(at("lib"), {"commit", "-qm", "renamed"});
    git(at("lib"), {"merge", "-q", "-m", "both", "side"});
    ASSERT_EQ(read(at("lib/new.md")), text + "nine\n");
    QSet<QString> titles;
    for (const auto& c: repo.log("new.md", 10)) {
        titles << c.title + ": " + c.path;
    }
    EXPECT_EQ(titles, (QSet<QString>{"renamed: new.md", "on the side, by its old name: old.md", "begun: old.md"}) + (titles & QSet<QString>{"both: new.md"}));
}

TEST_F(GitRepoTest, newFilesAreIgnored) {
    Repo repo = Repo::init(at("lib"));
    for (const char* f: {"a.md", "build/x.log", "build/deep/y.log", "sub/z.aux", "z.aux", "[draft] *1.pdf", "d1.pdf", "!x#.tmp", "sub/build/k.txt"}) {
        write(at(QStringLiteral("lib/") + f), "x\n");
    }
    write(at("lib/.gitignore"), "# mine\r\n*.bak");  // (no end of line, and those of Windows)
    repo.commit({"a.md", ".gitignore"}, "1", ann);
    repo.ignore("build/x.log", Repo::Ignored::Folder);
    repo.ignore("z.aux", Repo::Ignored::Kind);
    repo.ignore("[draft] *1.pdf");
    repo.ignore("!x#.tmp");
    EXPECT_EQ(read(at("lib/.gitignore")), "# mine\r\n*.bak\r\n/build/\r\n*.aux\r\n/\\[draft] \\*1.pdf\r\n/!x#.tmp\r\n");
    EXPECT_EQ(changed(repo), (QStringList{"M .gitignore", "+ d1.pdf", "+ sub/build/k.txt"})) << "these, and no others";
    if (hasGit()) {
        EXPECT_EQ(git(at("lib"), {"status", "--porcelain", "-uall"}), "M .gitignore\n?? d1.pdf\n?? sub/build/k.txt") << "as git reads it";
        // Added for a commit elsewhere
        git(at("lib"), {"add", "d1.pdf"});
        repo.ignore("d1.pdf");
        EXPECT_EQ(changed(repo), (QStringList{"M .gitignore", "+ sub/build/k.txt"}));
    }
    EXPECT_FALSE(failure([&] { repo.ignore("noSuffix", Repo::Ignored::Kind); }).isEmpty());
    EXPECT_FALSE(failure([&] { repo.ignore("d1.pdf", Repo::Ignored::Folder); }).isEmpty());
    write(at("lib/sub/build/.gitignore"), "*.txt\n!k.txt\n");
    EXPECT_TRUE(failure([&] { repo.ignore("sub/build/k.txt"); }).contains(".gitignore"));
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
    write(at("lib/short.pdf"), "%PDF");  // (shorter than a pointer)
    const auto kept = [&] {
        int files = 0;
        for (QDirIterator it(at("lib/.git/lfs"), QDir::Files, QDirIterator::Subdirectories); it.hasNext(); ++files) {
            it.next();
        }
        return files;
    };
    const QString first = repo.commit({".gitattributes", "a.pdf", "empty.pdf", "short.pdf"}, "1", ann);
    EXPECT_EQ(changed(repo), QStringList{});
    EXPECT_EQ(kept(), 2) << "nothing is left over";
    QByteArray other = one;
    other[5] = '2';
    write(at("lib/a.pdf"), other);  // (as long as before)
    EXPECT_EQ(changed(repo), QStringList{"M a.pdf"});
    write(at("lib/a.pdf"), two);
    EXPECT_EQ(changed(repo), QStringList{"M a.pdf"});
    EXPECT_EQ(kept(), 2) << "looking keeps nothing";
    EXPECT_EQ(repo.fileAt(first, "short.pdf"), "%PDF");
    EXPECT_EQ(repo.sizeAt(first, "a.pdf"), one.size());
    EXPECT_EQ(repo.sizeAt(first, "none.pdf"), std::nullopt);
    EXPECT_FALSE(repo.saveAt(first, "none.pdf", at("none.pdf")));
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
