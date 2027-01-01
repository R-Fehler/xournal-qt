/*
 * xournal-qt: a git repository in a folder (qt/docs/features/git.md): what was changed, commits, old versions, branches,
 * and the exchange with a server. libgit2 does it; the program git is not needed, and everything is as git does it, so both
 * can be used on a repository.
 *
 * Each call may take long: on a worker thread, a Repo made for it. What does not work throws a Failure, and the folder is as
 * it was.
 *
 * A merge that cannot be done by itself touches nothing: the two versions are in git, the folder keeps one's own, and what
 * was chosen for each file is kept in .git/xournal-qt-merge.json until all are. So one can go on working, choose later, or
 * not at all.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <memory>
#include <optional>
#include <vector>

#include "GitHttp.h"
#include "GitLfs.h"

struct git_repository;
struct git_commit;
struct git_tree;
struct git_oid;
struct git_index;
struct git_index_entry;

namespace xqt::git {

/// Who makes a commit
struct Person {
    QString name, email;
    bool complete() const { return !name.isEmpty() && !email.isEmpty(); }
};

struct FileChange {
    enum class Kind { New, Changed, Deleted, Renamed };
    QString path;  ///< in the repository, with "/"
    Kind kind = Kind::Changed;
    QString from = {};  ///< Renamed: what it was called before (it may be changed, too)
    bool operator==(const FileChange&) const = default;
};

struct Commit {
    QString id;  ///< whole, in hex
    QString title, text;
    Person author;
    QDateTime when;
    bool pushed = false;
    bool merge = false;
    QString path = {};  ///< in the log of a file: what it was called in this commit
};

/// A file changed here and on the server so that git cannot put both together
struct Conflict {
    QString path;
    bool isText = false;  ///< both sides are text: its places can be chosen one by one
    bool hereGone = false, thereGone = false;  ///< deleted on that side
    bool chosen = false;
};
/// A piece of a text with conflicts, from the top: the same for both, or what each has there
struct Piece {
    bool conflict = false;
    QString same, mine, theirs;
};

struct State {
    QString root, branch;  ///< (branch: "" when a single commit is checked out)
    QString head;          ///< the last commit's id ("": none yet)
    QString remote;        ///< the server's address, without a login ("": none)
    bool known = false;    ///< the branch is on the server as far as is known here
    int ahead = 0, behind = 0;  ///< commits to push, and to pull as far as is known here
    std::vector<FileChange> files;
    std::vector<Conflict> conflicts;
    QString busy;          ///< something another git program began and did not finish ("": nothing)
    bool canUndo = false;  ///< the last commit can be taken back
    bool lfs = false;      ///< .gitattributes gives files to Git LFS
};

struct Branch {
    QString name;
    bool current = false;
    bool onlyThere = false;  ///< on the server, not here yet
};

/// What an exchange with the server did
struct Exchange {
    int received = 0, sent = 0;  ///< commits
    int conflicts = 0;           ///< files to choose (then nothing was sent)
    int missing = 0;             ///< big files the server does not have
    bool files = false;          ///< the folder's files changed
};

class Repo {
public:
    /// libgit2 is ready (any number of times)
    static void setUp();
    /// The folder of the repository that `folder` is in ("": none)
    static QString find(const QString& folder);

    explicit Repo(const QString& root);
    Repo(Repo&&) noexcept;
    ~Repo();

    /// A new repository in a folder, with nothing committed
    static Repo init(const QString& folder);
    /// A copy of the one at `url` in a new folder. Returns how many big files the server did not have.
    static int clone(const QUrl& url, const QString& folder, Network& network);

    State state() const;
    Person person() const;  ///< of git's own settings
    QString root() const;

    /// Commits these files as they are now, and only them. Returns the commit.
    QString commit(const QStringList& paths, const QString& message, const Person& person);
    /// The newest commits of this branch, those that changed `path` if it is given (a file or a folder). A file is followed
    /// to its earlier names: git keeps no renames, they are found by the files being alike, as "git log --follow" does.
    std::vector<Commit> log(const QString& path, int most, int skip = 0) const;
    std::vector<FileChange> changesOf(const QString& commit) const;
    /// What the file that is called `path` in a commit was called before it (mostly the same)
    QString nameBefore(const QString& commit, const QString& path) const;
    /// A file as it was in a commit ("HEAD", an id, "<id>^"); nothing: it was not there. A big file that is not here is
    /// fetched if there is a network.
    std::optional<QByteArray> fileAt(const QString& commit, const QString& path) const;
    /// How long it was (also if it is not here)
    std::optional<qint64> sizeAt(const QString& commit, const QString& path) const;
    /// … written into a file of this name, without having it in memory if it is a big one; false: it was not there
    bool saveAt(const QString& commit, const QString& path, const QString& file) const;
    /// The folder's file as it was then (or gone, if it was not there); to be committed
    /// `to`: what it is called now, if that is another name.
    void restore(const QString& commit, const QString& path, const QString& to = {});
    /// The folder's files as in the last commit. Those that are not in it stay: they are returned.
    QStringList discard(const QStringList& paths);
    enum class Ignored {
        File,    ///< this one
        Kind,    ///< all with its suffix, in every folder
        Folder,  ///< all in its folder
    };
    /// A new file is not shown and not committed from now on: a line in the repository's .gitignore, which is a change to
    /// commit itself. What is in git already stays in it.
    void ignore(const QString& path, Ignored what = Ignored::File);
    /// A new commit that takes the changes of one back
    void revert(const QString& commit, const Person& person);
    /// The last commit is gone, its changes are not committed again
    void undoLast();

    std::vector<Branch> branches() const;
    void switchTo(const QString& branch);
    void createBranch(const QString& name);

    void setRemote(const QUrl& url);
    /// The address requests go to: an SSH address as https
    QUrl remoteUrl() const;
    static QUrl asHttps(const QString& address);

    /// Only asks the server what is new, and leaves the folder and the branch as they are. Returns how many commits are
    /// there and not here (State::behind).
    int lookForNews(Network& network);
    /// Gets the server's commits and puts them together with one's own
    Exchange pull(Network& network, const Person& person);
    /// Gives the server one's own. Kind::Behind: it has some that are not here.
    Exchange push(Network& network);

    std::vector<Piece> piecesOf(const QString& path) const;
    /// One side of a file with a conflict (nothing: it is deleted there)
    std::optional<QByteArray> sideOf(const QString& path, bool theirs) const;
    /// … written into a file of this name; false: it was deleted there
    bool saveSide(const QString& path, bool theirs, const QString& file) const;
    void choose(const QString& path, bool theirs);
    void choose(const QString& path, const QByteArray& text);
    void forgetChoices();
    /// Both together, once everything is chosen
    Exchange finishMerge(const Person& person);

    /// New PDFs and pictures go to Git LFS (.gitattributes is changed, not committed)
    void useLfs();

private:
    struct Merge;
    explicit Repo(git_repository* repository): repo(repository) {}
    void mustBeIdle() const;
    std::unique_ptr<Merge> mergeWithServer() const;
    /// Gets the server's commits; the name of its main branch
    QString fetch(Network& network);
    Exchange merge(const Person& person);
    void checkOut(const git_tree* tree);
    int fetchBigFiles(const git_tree* from, const git_tree* to) const;
    std::optional<git_oid> blobAt(const QString& commit, const QString& path) const;
    QByteArray contentOf(const git_oid& blob, const QString& path) const;
    void save(const git_oid& blob, const QString& path, const QString& file) const;
    /// The file of a pointer, fetched if it is not here
    QString bigFile(const lfs::Pointer& pointer) const;

    git_repository* repo = nullptr;
};

}  // namespace xqt::git
