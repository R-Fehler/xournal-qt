/*
 * xournal-qt: git for the window (qt/docs/features/git.md): `app.git`, the repository the library is in. What was changed,
 * commits, history, old versions, branches, a server and its conflicts, for GitSheet.qml and the cards.
 *
 * git::Repo does the work, on one worker thread, one thing after the other. Before anything that reads or changes the
 * folder the open documents are saved; after it they are shown as they are now. What needs a login or a name asks for it
 * and then goes on.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <atomic>
#include <functional>
#include <memory>

#include "git/GitRepo.h"

namespace xqt {

class SourceDocument;

class GitControl final: public QObject {
    Q_OBJECT
    /// The library is in a repository
    Q_PROPERTY(bool active READ active NOTIFY changed)
    /// The library can become one
    Q_PROPERTY(bool canBegin READ canBegin NOTIFY changed)
    /// {root, branch, server (its address, "": none), known, ahead, behind, files [{path, name, folder, kind ("new", "changed",
    /// "deleted"), here (in the library), suffix (all such files can be ignored; "": not notes or texts)}], conflicts [{path, name, folder, text, hereGone, thereGone, chosen}], chosen (all of
    /// them), other (something of another git program), canUndo, lfs, empty (no commit yet)}
    Q_PROPERTY(QVariantMap state READ state NOTIFY changed)
    /// Something runs that may take long: what ("": nothing), and how far (0 to 1; -1: not known)
    Q_PROPERTY(QString step READ step NOTIFY stepChanged)
    Q_PROPERTY(double progress READ progress NOTIFY stepChanged)
    /// The last exchange with the server in this session
    Q_PROPERTY(QDateTime lastSynced READ lastSynced NOTIFY changed)
    /// The server is asked what is new when the library opens (and the app comes back to the front)
    Q_PROPERTY(bool looksForNews READ looksForNews WRITE setLooksForNews NOTIFY changed)
    /// [{name, current, onlyThere}]
    Q_PROPERTY(QVariantList branches READ branches NOTIFY branchesChanged)
    /// Commits, the newest first: [{id, short, title, text, author, when, pushed, merge, path (what the file
    /// was called then)}]; those of a file or folder (historyOf)
    Q_PROPERTY(QVariantList commits READ commits NOTIFY historyChanged)
    Q_PROPERTY(bool moreCommits READ moreCommits NOTIFY historyChanged)
    Q_PROPERTY(QString historyOf READ historyOf NOTIFY historyChanged)
    /// The files of the commit that was asked for (showCommit)
    Q_PROPERTY(QVariantList commitFiles READ commitFiles NOTIFY commitFilesChanged)
    /// Two versions of a file (showChange, showUncommitted): {path, name, commit ("": not committed yet), text (both can be
    /// compared line by line), before, after, hadBefore, hasAfter, from (the commit renamed it from this)}; {}: being read
    Q_PROPERTY(QVariantMap compared READ compared NOTIFY comparedChanged)
    /// A text with conflicts (showConflict), from the top: [{conflict, same, mine, theirs}]
    Q_PROPERTY(QVariantList pieces READ pieces NOTIFY piecesChanged)

public:
    /// What it needs of the window
    struct Window {
        std::function<QString()> library;  ///< its folder ("": none that can have a repository)
        /// Saves the open documents in a folder, then goes on; false: one could not be saved
        std::function<void(const QString& folder, std::function<void(bool)> then)> save;
        std::function<void()> filesChanged;
        std::function<bool(const QString& path)> open;
        std::function<bool(const QString& path, const QString& beside)> openBeside;
        std::function<bool(const QString& path)> openLibrary;
        std::function<git::Person()> person;
        std::function<void(const git::Person&)> keepPerson;
        /// It may ask the server by itself what is new (a setting), and: change that
        std::function<bool()> looksForNews;
        std::function<void(bool)> keepLooksForNews;
    };
    explicit GitControl(Window window, QObject* parent = nullptr);
    ~GitControl() override;

    bool active() const { return !root.isEmpty(); }
    bool canBegin() const { return root.isEmpty() && looked && !window.library().isEmpty(); }
    QVariantMap state() const { return shown; }
    QString step() const { return doing; }
    double progress() const { return far; }
    QDateTime lastSynced() const { return synced; }
    bool looksForNews() const { return window.looksForNews(); }
    void setLooksForNews(bool on);
    QVariantList branches() const { return branchList; }
    QVariantList commits() const { return commitList; }
    bool moreCommits() const { return more; }
    QString historyOf() const { return logPath; }
    QVariantList commitFiles() const { return fileList; }
    QVariantMap compared() const { return two; }
    QVariantList pieces() const { return pieceList; }

    /// Looks again a moment later: files changed, the app is in front again
    Q_INVOKABLE void refresh();
    /// The app is in front again: looks at the files, and at the server if that was a while ago
    void comeBack();
    /// A document of the library (a path) has changes that are not committed
    Q_INVOKABLE bool isChanged(const QString& path) const;
    /// The path in the repository ("": not in it)
    Q_INVOKABLE QString inside(const QString& path) const;

    // --- a repository ---
    Q_INVOKABLE void begin(bool lfs);
    /// A copy of one in a new library. `name`: "" as it is called there. Opens it.
    Q_INVOKABLE void clone(const QString& address, const QString& name);
    Q_INVOKABLE QString nameOf(const QString& address) const;
    /// "" or why the address cannot be used. One with a login in it: it is kept as one.
    Q_INVOKABLE QString problemOf(const QString& address) const;
    Q_INVOKABLE void setServer(const QString& address);
    Q_INVOKABLE void useLfs();

    // --- commits ---
    /// A message for these files: "Update notes.typ and 2 more"
    Q_INVOKABLE QString suggestedMessage(const QStringList& paths) const;
    Q_INVOKABLE void commit(const QStringList& paths, const QString& message);
    /// Commits the files (none: nothing), gets what is new, puts both together, sends one's own
    Q_INVOKABLE void sync(const QStringList& paths, const QString& message);
    Q_INVOKABLE void pull();
    Q_INVOKABLE void push();
    Q_INVOKABLE void discard(const QStringList& paths);
    /// A new file is not shown any more: "file", "kind" (all with its suffix) or "folder"
    Q_INVOKABLE void ignore(const QString& path, const QString& what);
    Q_INVOKABLE void undoLast();
    Q_INVOKABLE void revert(const QString& commit);

    // --- history ---
    /// Of a file or a folder in the repository; "": all
    Q_INVOKABLE void showHistory(const QString& path);
    Q_INVOKABLE void showMore();
    Q_INVOKABLE void showCommit(const QString& commit);
    /// What a commit did to a file; what was done since the last one
    Q_INVOKABLE void showChange(const QString& commit, const QString& path);
    Q_INVOKABLE void showUncommitted(const QString& path);
    /// A file as it was after a commit (`before`: before it), in a tab of its own, to read
    Q_INVOKABLE void openVersion(const QString& commit, const QString& path, bool before = false);
    /// `now`: what it is called today, if it was renamed since ("": the same)
    Q_INVOKABLE void restore(const QString& commit, const QString& path, const QString& now = {});
    /// The text of its last commit, for its marks and its list of changes (SourceChanges::Committed), from now on: read
    /// again whenever this looks at the files. In whatever repository its file is, not only the library's.
    Q_INVOKABLE void compareWithCommit(xqt::SourceDocument* document);

    // --- branches ---
    Q_INVOKABLE void readBranches();
    Q_INVOKABLE void switchTo(const QString& branch);
    Q_INVOKABLE void createBranch(const QString& name);

    // --- conflicts ---
    Q_INVOKABLE void showConflict(const QString& path);
    Q_INVOKABLE void chooseSide(const QString& path, bool theirs);
    Q_INVOKABLE void chooseText(const QString& path, const QString& text);
    /// One's own version and the server's beside each other
    Q_INVOKABLE void openConflict(const QString& path);
    Q_INVOKABLE void forgetChoices();
    /// Everything is chosen: both together, and to the server
    Q_INVOKABLE void finishMerge();

    // --- what it asked for ---
    /// The login for loginWanted's server; goes on with what asked. `keep`: in the system's keychain, once it worked.
    Q_INVOKABLE void giveLogin(const QString& user, const QString& password, bool keep = false);
    /// There is a keychain for it
    Q_INVOKABLE bool canKeepLogin() const;
    /// The login of the repository's server is not known any more, here and in the keychain
    Q_INVOKABLE void forgetLogin();
    Q_INVOKABLE void givePerson(const QString& name, const QString& email);
    Q_INVOKABLE void giveUp() { again = nullptr; }
    /// Where a server's tokens are made ("": not known)
    Q_INVOKABLE QString tokenPage(const QString& host) const;
    Q_INVOKABLE void openTokenPage(const QString& host) const;
    Q_INVOKABLE void stop();

    bool idle() const { return running == 0; }

Q_SIGNALS:
    void changed();
    void stepChanged();
    void branchesChanged();
    void historyChanged();
    void commitFilesChanged();
    void comparedChanged();
    void piecesChanged();
    /// A login is needed for this server; `refused`: the last one was. `tokenOnly`: it takes no passwords.
    void loginWanted(const QString& host, const QString& user, bool refused, bool tokenOnly);
    void personWanted(const QString& name, const QString& email);
    /// Found by itself: this many commits are on the server and not here
    void news(int commits);
    /// A sentence for the user
    void done(const QString& text);
    void failed(const QString& text);

private:
    using Then = std::function<void()>;
    /// What a job has on the worker
    struct Work {
        std::atomic_bool& stopped;
        git::Network::Progress progress;
    };
    using Job = std::function<Then(Work&)>;
    /// Runs a job on the worker, then what it returns here. `step`: what is said meanwhile ("": nothing).
    void run(const QString& step, Job job, Then retry = {});
    /// … with the open documents saved before it, and shown as they are after it
    void runOnFiles(const QString& step, Job job, Then retry = {});
    void exchange(bool pulls, bool pushes);
    /// Asks the server what is new, beside everything else. What does not work is not said: nobody asked for it.
    void lookForNews(bool askedKeychain = false);
    void stopLookingForNews();
    void look();
    void show(const git::State& state);
    void fail(const git::Failure& failure, const Then& retry);
    /// Somebody for a commit, or it asks and `then` is called later
    bool hasPerson(git::Person& person, Then then);
    git::Login loginFor(const QUrl& url) const;
    /// The server of `asking` wants a login: the keychain's, if it was not asked yet, else the user's
    void findLogin(const Then& retry);
    void askLogin(const git::Login& refused, const Then& retry);
    /// It did what was asked: kept, if it is to be
    void loginWorked(const QUrl& url);
    QUrl withoutLogin(const QString& address);
    /// Where a version of a file is put to be read
    QString versionFile(const QString& version, const QString& path) const;
    void readCommits(int from);
    void readCommitted(SourceDocument* document);
    void readCommitted();

    const Window window;
    QString root;  ///< the repository's folder
    bool looked = false;
    QVariantMap shown;
    QSet<QString> changedFiles;
    git::Person configured;  ///< (of git's own settings)
    QString doing;
    double far = -1;
    QDateTime synced;
    QVariantList branchList, commitList, fileList, pieceList;
    bool more = false;
    QString logPath;
    QVariantMap two;
    QList<QPointer<SourceDocument>> texts;  ///< compared with their last commit

    Then again;  ///< what waits for a login or a name
    QUrl asking;
    int opening = 0;  ///< the keychain is being asked (which time; an older answer is not waited for any more)
    bool waitsForKeychain = false;
    int running = 0;
    bool lookAgain = false;
    QTimer soon;
    std::shared_ptr<std::atomic_bool> stopped;
    QThreadPool worker;
    std::shared_ptr<std::atomic_bool> scoutStopped;  ///< (null: it does not look for news)
    QThreadPool scout;  ///< looks for news; a server that does not answer holds nothing up
};

}  // namespace xqt
