#include "GitControl.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>

#include "editor/TextDiff.h"
#include "session/DocumentSession.h"
#include "session/TextFile.h"
#include "session/VersionCache.h"
#include "shell/DocumentFiles.h"
#include "shell/Library.h"
#include "shell/SystemApps.h"

#include "LoginStore.h"
#include "SourceChanges.h"
#include "SourceDocument.h"
#include "filesystem.h"

namespace xqt {

using git::Failure;
using git::FileChange;
using git::Repo;

namespace {
constexpr int A_MOMENT = 400;      ///< ms until it looks again
constexpr int A_WHILE = 5 * 60;    ///< s until the server is asked again what is new
constexpr int PAGE = 50;           ///< commits read at once
constexpr int TRIES = 3;           ///< when others push at the same moment
constexpr qsizetype LONGEST = 2'000'000;  ///< bytes of a text to compare (as the editor's longest)

/// The logins given or read while the app runs, by server (git::serverOf). All windows have them.
QHash<QString, git::Login>& logins() {
    static QHash<QString, git::Login> all;
    return all;
}
/// The servers whose login the keychain was asked for: once while the app runs
QSet<QString>& askedKeychain() {
    static QSet<QString> all;
    return all;
}
/// When the server of a repository (its folder) was asked last what is new, while the app runs
QHash<QString, QDateTime>& askedForNews() {
    static QHash<QString, QDateTime> all;
    return all;
}
/// … whose login goes to the keychain when it has worked
QSet<QString>& toKeep() {
    static QSet<QString> all;
    return all;
}

bool isText(const QByteArray& bytes) {
    return bytes.size() <= LONGEST && !bytes.contains('\0') && QString::fromUtf8(bytes).toUtf8() == bytes;
}
QVariantMap nameParts(const QString& path) {
    const qsizetype slash = path.lastIndexOf(u'/');
    return {{"path", path}, {"name", path.mid(slash + 1)}, {"folder", slash < 0 ? QString() : path.left(slash)}};
}
QVariantMap fileRow(const FileChange& f) {
    QVariantMap row = nameParts(f.path);
    row["kind"] = f.kind == FileChange::Kind::New ? "new" : f.kind == FileChange::Kind::Deleted ? "deleted"
                : f.kind == FileChange::Kind::Renamed ? "renamed" : "changed";
    row["from"] = f.from;
    return row;
}
QVariantMap commitRow(const git::Commit& c) {
    return {{"id", c.id}, {"short", c.id.left(7)}, {"title", c.title}, {"text", c.text}, {"author", c.author.name},
            {"when", c.when}, {"pushed", c.pushed}, {"merge", c.merge}, {"path", c.path}};
}
/// A version of a file to compare: not there, or its bytes, if they can be a text (big ones are not read for it)
struct Side {
    bool there = false;
    std::optional<QByteArray> bytes = {};
    bool isText() const { return !there || (bytes && xqt::isText(*bytes)); }
};
Side sideAt(const Repo& repo, const QString& commit, const QString& path) {
    const auto size = repo.sizeAt(commit, path);
    if (!size || *size > LONGEST) {
        return {size.has_value()};
    }
    try {
        return {true, repo.fileAt(commit, path)};
    } catch (const Failure& f) {
        if (f.kind != Failure::Kind::Network) {
            throw;
        }
        return {true};  // (one of Git LFS that is on the server only)
    }
}
/// What is in the folder now
Side sideOnDisk(const QString& file) {
    QFile f(file);
    return !f.open(QIODevice::ReadOnly) ? Side{} : f.size() > LONGEST ? Side{true} : Side{true, f.readAll()};
}
QVariantMap comparison(const QString& path, const QString& commit, const Side& before, const Side& after) {
    QVariantMap row = nameParts(path);
    const bool text = before.isText() && after.isText();
    const auto wordsOf = [text](const Side& s) { return text && s.there ? QString::fromUtf8(*s.bytes) : QString(); };
    row.insert({{"commit", commit}, {"text", text}, {"hadBefore", before.there}, {"hasAfter", after.there},
                {"before", wordsOf(before)}, {"after", wordsOf(after)}});
    return row;
}
}  // namespace

GitControl::GitControl(Window w, QObject* parent): QObject(parent), window(std::move(w)), stopped(std::make_shared<std::atomic_bool>(false)) {
    Repo::setUp();
    worker.setMaxThreadCount(1);
    scout.setMaxThreadCount(1);
    soon.setSingleShot(true);
    soon.setInterval(A_MOMENT);
    connect(&soon, &QTimer::timeout, this, &GitControl::look);
}

GitControl::~GitControl() {
    *stopped = true;
    stopLookingForNews();
    worker.waitForDone();
    scout.waitForDone();
}

// --- Jobs ------------------------------------------------------------------------------------------------------------

void GitControl::run(const QString& step, Job job, Then retry) {
    ++running;
    if (!step.isEmpty()) {
        doing = step;
        far = -1;
        *stopped = false;
        Q_EMIT stepChanged();
    }
    worker.start([this, guard = QPointer(this), stop = stopped, job = std::move(job), retry = std::move(retry), long_ = !step.isEmpty()] {
        // (the destructor waits for this: `this` is there as long as it runs; what is posted may come later)
        Then then;
        Work work{*stop, [guard](const QString& step, qint64 done, qint64 total) {
                      QMetaObject::invokeMethod(qApp, [guard, step, done, total] {
                          if (guard && !guard->doing.isEmpty()) {
                              guard->doing = step;
                              guard->far = total > 0 ? double(done) / double(total) : -1;
                              Q_EMIT guard->stepChanged();
                          }
                      });
                  }};
        try {
            then = job(work);
        } catch (const Failure& f) {
            then = [this, f, retry] { fail(f, retry); };
        } catch (const std::exception& e) {
            then = [this, text = QString::fromUtf8(e.what())] { Q_EMIT failed(text); };
        }
        QMetaObject::invokeMethod(qApp, [this, guard, then, long_] {
            if (!guard) {
                return;
            }
            --running;
            if (long_) {
                doing.clear();
                Q_EMIT stepChanged();
            }
            if (then) {
                then();
            }
            if (guard && running == 0 && lookAgain) {
                look();
            }
        });
    });
}

void GitControl::runOnFiles(const QString& step, Job job, Then retry) {
    if (!doing.isEmpty()) {
        return;
    }
    doing = step;  // (nothing else begins while it saves)
    far = -1;
    Q_EMIT stepChanged();
    window.save(root, [guard = QPointer(this), this, step, job = std::move(job), retry = std::move(retry)](bool saved) {
        if (!guard) {
            return;
        }
        if (!saved) {
            doing.clear();
            Q_EMIT stepChanged();
            Q_EMIT failed(tr("A document could not be saved, so nothing was done in git."));
            return;
        }
        run(step, [this, job, retry](Work& work) -> Then {
            // (also after a failure: part of it may be done)
            const auto after = [this] {
                window.filesChanged();
                look();
            };
            try {
                Then then = job(work);
                return [then, after] {
                    after();
                    if (then) {
                        then();
                    }
                };
            } catch (const Failure& f) {
                return [this, f, after, retry] {
                    after();
                    fail(f, retry);
                };
            }
        });
    });
}

void GitControl::fail(const Failure& failure, const Then& retry) {
    switch (failure.kind) {
        case Failure::Kind::Cancelled:
            return;
        case Failure::Kind::Login: {
            findLogin(retry);
            return;
        }
        default:
            Q_EMIT failed(failure.text());
    }
}

void GitControl::stop() {
    *stopped = true;
    if (waitsForKeychain) {  // (its window may stay open: what it says then is not used)
        waitsForKeychain = false;
        ++opening;
        doing.clear();
        Q_EMIT stepChanged();
    }
}

// --- What is there ---------------------------------------------------------------------------------------------------

void GitControl::refresh() { soon.start(); }

void GitControl::comeBack() {
    refresh();
    // (only where it did so before: a library that just opens does it by itself)
    if (!root.isEmpty() && askedForNews().contains(root)) {
        lookForNews();
    }
}

void GitControl::setLooksForNews(bool on) {
    window.keepLooksForNews(on);
    if (!on) {
        stopLookingForNews();
    }
    Q_EMIT changed();
}

void GitControl::stopLookingForNews() {
    if (scoutStopped) {
        *scoutStopped = true;
        scoutStopped.reset();
    }
}

void GitControl::lookForNews(bool askedAlready) {
    const QUrl url = Repo::asHttps(shown.value("server").toString());
    const QDateTime now = QDateTime::currentDateTime();
    if (root.isEmpty() || !doing.isEmpty() || scoutStopped || !looksForNews() || (url.scheme() != "https" && url.scheme() != "http")) {
        return;
    }
    const QDateTime last = askedForNews().value(root);
    if (!askedAlready && last.isValid() && last.secsTo(now) < A_WHILE) {
        return;
    }
    const bool first = askedAlready || !last.isValid();
    askedForNews()[root] = now;
    scoutStopped = std::make_shared<std::atomic_bool>(false);
    scout.start([this, guard = QPointer(this), stop = scoutStopped, root = root, url, login = loginFor(url), first, askedAlready] {
        int found = 0;
        bool wantsLogin = false;
        try {
            git::Network network(url, login, *stop, [](const QString&, qint64, qint64) {});
            found = Repo(root).lookForNews(network);
        } catch (const Failure& f) {
            wantsLogin = f.kind == Failure::Kind::Login && login.empty() && !askedAlready;
        } catch (const std::exception&) {
        }
        QMetaObject::invokeMethod(qApp, [this, guard, stop, root, url, found, wantsLogin, first] {
            if (!guard || *stop) {
                return;
            }
            scoutStopped.reset();
            const QString server = git::serverOf(url);
            if (root != this->root) {
                lookForNews();  // (another library was opened meanwhile)
            } else if (wantsLogin && canKeepLogin() && !askedKeychain().contains(server)) {
                // (if it waits for its own password, that is all: Sync asks it again, or the user)
                LoginStore::instance()->read(server, [this, guard, server](const std::optional<git::Login>& login) {
                    if (!guard) {
                        return;
                    }
                    askedKeychain() << server;
                    if (login && !logins().contains(server)) {
                        logins()[server] = *login;
                        lookForNews(true);
                    }
                });
            } else if (found > 0) {
                const bool more = found > shown.value("behind").toInt();
                look();
                if (first || more) {
                    Q_EMIT news(found);
                }
            }
        });
    });
}

void GitControl::look() {
    soon.stop();
    if (running > 0) {
        lookAgain = true;
        return;
    }
    lookAgain = false;
    const QString library = window.library();
    run({}, [this, library](Work&) -> Then {
        const QString found = library.isEmpty() ? QString() : Repo::find(library);
        if (found.isEmpty()) {
            return [this] {
                looked = true;
                root.clear();
                shown.clear();
                changedFiles.clear();
                Q_EMIT changed();
                readCommitted();
            };
        }
        const Repo repo(found);
        return [this, state = repo.state(), person = repo.person()] {
            looked = true;
            configured = person;
            show(state);
            readCommitted();
        };
    });
}

void GitControl::show(const git::State& state) {
    root = state.root;
    const QString library = QDir(window.library()).canonicalPath();
    const QString here = library == root ? QString() : QDir(root).relativeFilePath(library) + u'/';
    QVariantList files, conflicts;
    // (to ignore all of these would leave out the notes one writes later, without a word)
    static const QSet<QString> ownKinds{"xopp", "typ", "md", "txt"};
    changedFiles.clear();
    for (const FileChange& f: state.files) {
        QVariantMap row = fileRow(f);
        row["here"] = f.path.startsWith(here);
        row["suffix"] = ownKinds.contains(QFileInfo(f.path).suffix().toLower()) ? QString() : QFileInfo(f.path).suffix();
        files << row;
        changedFiles << f.path;
    }
    bool chosen = true;
    for (const git::Conflict& c: state.conflicts) {
        QVariantMap row = nameParts(c.path);
        row.insert({{"text", c.isText}, {"hereGone", c.hereGone}, {"thereGone", c.thereGone}, {"chosen", c.chosen}});
        conflicts << row;
        chosen = chosen && c.chosen;
    }
    const QVariantMap was = std::exchange(shown, {{"root", state.root}, {"branch", state.branch}, {"server", state.remote},
            {"known", state.known}, {"ahead", state.ahead}, {"behind", state.behind}, {"files", files}, {"conflicts", conflicts},
            {"chosen", chosen && !conflicts.isEmpty()}, {"other", state.busy}, {"canUndo", state.canUndo}, {"lfs", state.lfs},
            {"empty", state.head.isEmpty()}, {"head", state.head}});
    if (was.value("head") != shown.value("head") || was.value("ahead") != shown.value("ahead") || was.value("root") != shown.value("root")) {
        if (!commitList.isEmpty()) {
            readCommits(0);
        }
    }
    if (was != shown) {  // (else the lists would be made anew, and jump to their beginning)
        Q_EMIT changed();
    }
    if (was.value("root") != shown.value("root")) {
        lookForNews();
    }
}

QString GitControl::inside(const QString& path) const {
    if (root.isEmpty()) {
        return {};
    }
    const QFileInfo info(path);
    // (a deleted file has no canonical path: its folder has)
    const QString folder = QFileInfo(info.path()).canonicalFilePath();
    const QString whole = (folder.isEmpty() ? info.path() : folder) + u'/' + info.fileName();
    return whole.startsWith(root + u'/') ? whole.mid(root.size() + 1) : QString();
}

bool GitControl::isChanged(const QString& path) const {
    if (changedFiles.isEmpty()) {
        return false;
    }
    const QString own = inside(path);
    if (own.isEmpty()) {
        return false;
    }
    // (the card of a PDF or a picture stands for its notes, too)
    const QString stem = own.left(own.lastIndexOf(u'.'));
    return changedFiles.contains(own) || changedFiles.contains(own + ".xopp") || changedFiles.contains(stem + ".xopp");
}

// --- A repository ----------------------------------------------------------------------------------------------------

void GitControl::begin(bool lfs) {
    const QString folder = window.library();
    if (folder.isEmpty() || active()) {
        return;
    }
    run(tr("Beginning"), [this, folder, lfs](Work&) -> Then {
        Repo repo = Repo::init(folder);
        if (lfs) {
            repo.useLfs();
        }
        return [this] { look(); };
    });
}

void GitControl::useLfs() {
    runOnFiles(tr("Git LFS"), [root = root](Work&) -> Then {
        Repo(root).useLfs();
        return {};
    });
}

QUrl GitControl::withoutLogin(const QString& address) {
    QUrl url = Repo::asHttps(address.trimmed());
    if (!url.password().isEmpty()) {
        QUrl bare = url;
        bare.setUserInfo({});
        logins()[git::serverOf(bare)] = {url.userName(QUrl::FullyDecoded), url.password(QUrl::FullyDecoded)};
        toKeep() << git::serverOf(bare);
    }
    url.setUserInfo({});
    return url;
}

QString GitControl::problemOf(const QString& address) const {
    const QString trimmed = address.trimmed();
    const QUrl url = Repo::asHttps(trimmed);
    if (trimmed.isEmpty() || !url.isValid() || url.host().isEmpty() || url.path().size() < 2) {
        return tr("The address looks like https://example.org/name/notes.git");
    }
    const bool local = url.host() == "localhost" || url.host() == "127.0.0.1";
    if (url.scheme() != "https" && !(url.scheme() == "http" && local)) {
        return tr("Only https:// addresses: anything else would send the login unprotected.");
    }
    return {};
}

QString GitControl::nameOf(const QString& address) const {
    QString name = QUrl(Repo::asHttps(address.trimmed())).path();
    while (name.endsWith(u'/')) {
        name.chop(1);
    }
    name = name.mid(name.lastIndexOf(u'/') + 1);
    return name.endsWith(".git") ? name.chopped(4) : name;
}

void GitControl::clone(const QString& address, const QString& wanted) {
    const QString name = wanted.trimmed().isEmpty() ? nameOf(address) : wanted.trimmed();
    if (const QString problem = problemOf(address); !problem.isEmpty()) {
        Q_EMIT failed(problem);
        return;
    }
    const fs::path folder = Library::librariesFolder() / fs::path(name.toStdString());
    std::error_code ec;
    if (!DocumentFiles::validName(name.toStdString()) || fs::exists(folder, ec)) {
        Q_EMIT failed(tr("A library named “%1” cannot be created (the name is taken or not allowed).").arg(name));
        return;
    }
    const QUrl url = withoutLogin(address);
    asking = url;
    const QString to = QString::fromStdString(folder.string());
    const Then retry = [this, url, name] { clone(url.toString(), name); };
    run(tr("Getting the repository"), [this, url, to, login = loginFor(url)](Work& work) -> Then {
        git::Network network(url, login, work.stopped, work.progress);
        const int missing = Repo::clone(url, to, network);
        return [this, to, missing, url] {
            loginWorked(url);
            if (missing > 0) {
                Q_EMIT failed(tr("%n big file(s) (Git LFS) are not on the server. Small text files are in their places.", "", missing));
            }
            window.openLibrary(to);
        };
    }, retry);
}

void GitControl::setServer(const QString& address) {
    if (const QString problem = problemOf(address); !problem.isEmpty()) {
        Q_EMIT failed(problem);
        return;
    }
    run(tr("Server"), [this, root = root, url = withoutLogin(address)](Work&) -> Then {
        Repo(root).setRemote(url);
        return [this] { look(); };
    });
}

// --- Commits ---------------------------------------------------------------------------------------------------------

QString GitControl::suggestedMessage(const QStringList& paths) const {
    if (paths.isEmpty()) {
        return {};
    }
    QSet<QString> kinds;
    for (const QVariant& f: shown.value("files").toList()) {
        if (paths.contains(f.toMap().value("path").toString())) {
            kinds << f.toMap().value("kind").toString();
        }
    }
    const QString first = paths.front().mid(paths.front().lastIndexOf(u'/') + 1);
    const QString what = paths.size() == 1 ? first : tr("%1 and %2 more").arg(first).arg(paths.size() - 1);
    return (kinds == QSet<QString>{"new"} ? tr("Add %1") : kinds == QSet<QString>{"deleted"} ? tr("Delete %1") : tr("Update %1")).arg(what);
}

bool GitControl::hasPerson(git::Person& person, Then then) {
    person = configured.complete() ? configured : window.person();
    if (person.complete()) {
        return true;
    }
    again = std::move(then);
    Q_EMIT personWanted(person.name, person.email);
    return false;
}

void GitControl::commit(const QStringList& paths, const QString& message) {
    git::Person person;
    if (!hasPerson(person, [this, paths, message] { commit(paths, message); })) {
        return;
    }
    runOnFiles(tr("Committing"), [this, root = root, paths, message, person](Work&) -> Then {
        Repo(root).commit(paths, message, person);
        return [this, n = static_cast<int>(paths.size())] { Q_EMIT done(tr("%n file(s) committed", "", n)); };
    });
}

void GitControl::sync(const QStringList& paths, const QString& message) {
    if (paths.isEmpty()) {
        exchange(true, true);
        return;
    }
    git::Person person;
    if (!hasPerson(person, [this, paths, message] { sync(paths, message); })) {
        return;
    }
    runOnFiles(tr("Committing"), [this, root = root, paths, message, person](Work&) -> Then {
        Repo(root).commit(paths, message, person);
        return [this] { exchange(true, true); };
    });
}

void GitControl::pull() { exchange(true, false); }
void GitControl::push() { exchange(false, true); }

void GitControl::exchange(bool pulls, bool pushes) {
    git::Person person;
    const Then retry = [this, pulls, pushes] { exchange(pulls, pushes); };
    // (a merge is a commit, too)
    if (pulls && !hasPerson(person, retry)) {
        return;
    }
    if (!doing.isEmpty()) {
        return;
    }
    doing = tr("Connecting");
    Q_EMIT stepChanged();
    stopLookingForNews();
    window.save(root, [guard = QPointer(this), this, pulls, pushes, person, retry](bool saved) {
        if (!guard) {
            return;
        }
        if (!saved) {
            doing.clear();
            Q_EMIT stepChanged();
            Q_EMIT failed(tr("A document could not be saved, so nothing was done in git."));
            return;
        }
        // (the address is the repository's own: it may have been changed elsewhere)
        QUrl url;
        try {
            url = Repo(root).remoteUrl();
        } catch (const Failure& f) {
            doing.clear();
            Q_EMIT stepChanged();
            fail(f, {});
            return;
        }
        asking = url;
        run(tr("Connecting"), [this, root = root, url, pulls, pushes, person, login = loginFor(url)](Work& work) -> Then {
            scout.waitForDone();  // (it was stopped; not two at once at the server's branches)
            Repo repo(root);
            git::Network network(url, login, work.stopped, work.progress);
            git::Exchange sum;
            const auto add = [&](const git::Exchange& e) {
                sum.received += e.received;
                sum.sent += e.sent;
                sum.missing += e.missing;
                sum.conflicts = e.conflicts;
                sum.files = sum.files || e.files;
            };
            std::optional<Failure> problem;
            try {
                for (int i = 1;; ++i) {
                    if (pulls) {
                        add(repo.pull(network, person));
                    }
                    if (!pushes || sum.conflicts > 0) {
                        break;
                    }
                    try {
                        add(repo.push(network));
                        break;
                    } catch (const Failure& f) {
                        if (f.kind != Failure::Kind::Behind || !pulls || i == TRIES) {
                            throw;
                        }
                    }
                }
            } catch (const Failure& f) {
                if (!sum.files) {
                    throw;
                }
                problem.emplace(f);  // (the folder changed before it: shown as it is)
            }
            return [this, sum, problem, pulls, pushes, url] {
                if (sum.files) {
                    window.filesChanged();
                }
                if (problem) {
                    look();
                    fail(*problem, [this, pulls, pushes] { exchange(pulls, pushes); });
                    return;
                }
                synced = QDateTime::currentDateTime();
                askedForNews()[this->root] = synced;
                Q_EMIT changed();
                look();
                loginWorked(url);
                if (sum.missing > 0) {
                    Q_EMIT failed(tr("%n big file(s) (Git LFS) are not on the server. Small text files are in their places.", "", sum.missing));
                } else if (sum.conflicts == 0) {  // (else the sheet asks)
                    QStringList parts;
                    if (sum.received > 0) {
                        parts << tr("%n commit(s) received", "", sum.received);
                    }
                    if (sum.sent > 0) {
                        parts << tr("%n sent", "", sum.sent);
                    }
                    Q_EMIT done(parts.isEmpty() ? tr("Everything is up to date") : parts.join(", "));
                }
            };
        }, [this, retry] {
            look();
            retry();
        });
    });
}

void GitControl::discard(const QStringList& paths) {
    runOnFiles(tr("Discarding"), [this, root = root, paths](Work&) -> Then {
        Repo repo(root);
        if (const QString busy = repo.state().busy; !busy.isEmpty()) {
            throw Failure(busy);
        }
        // What is there now goes to the trash, where there is one
        const bool trash = SystemApps::canTrash();
        for (const QString& p: paths) {
            const QString file = root + u'/' + p;
            if (trash && QFileInfo(file).isFile() && !SystemApps::instance().moveToTrash(file)) {
                throw Failure(tr("%1 could not be moved to the trash, so it stays as it is.").arg(p));
            }
        }
        for (const QString& p: repo.discard(paths)) {
            QFile::remove(root + u'/' + p);  // (a new file; without a trash the window has asked)
        }
        return [this, n = static_cast<int>(paths.size())] { Q_EMIT done(tr("Changes of %n file(s) discarded", "", n)); };
    });
}

void GitControl::ignore(const QString& path, const QString& what) {
    const Repo::Ignored how = what == "kind" ? Repo::Ignored::Kind : what == "folder" ? Repo::Ignored::Folder : Repo::Ignored::File;
    run(tr("Ignoring"), [this, root = root, path, how](Work&) -> Then {
        try {
            Repo(root).ignore(path, how);
        } catch (const Failure& f) {
            return [this, f] {
                look();
                fail(f, {});
            };
        }
        const QFileInfo info(path);
        const QString name = how == Repo::Ignored::Kind ? "*." + info.suffix() : how == Repo::Ignored::Folder ? info.path() + u'/' : info.fileName();
        return [this, name] {
            look();
            Q_EMIT done(tr("%1 is ignored from now on (a line in .gitignore)").arg(name));
        };
    });
}

void GitControl::undoLast() {
    runOnFiles(tr("Undoing"), [this, root = root](Work&) -> Then {
        Repo(root).undoLast();
        return [this] { Q_EMIT done(tr("The last commit is undone; its changes are still in the files")); };
    });
}

void GitControl::revert(const QString& commit) {
    git::Person person;
    if (!hasPerson(person, [this, commit] { revert(commit); })) {
        return;
    }
    runOnFiles(tr("Reverting"), [this, root = root, commit, person](Work&) -> Then {
        Repo(root).revert(commit, person);
        return [this] { Q_EMIT done(tr("Reverted with a new commit")); };
    });
}

// --- History ---------------------------------------------------------------------------------------------------------

void GitControl::showHistory(const QString& path) {
    if (logPath != path) {
        commitList.clear();
        more = false;
    }
    logPath = path;
    Q_EMIT historyChanged();
    readCommits(0);
}

void GitControl::showMore() { readCommits(static_cast<int>(commitList.size())); }

void GitControl::readCommits(int from) {
    const int most = from == 0 ? std::max<int>(PAGE, static_cast<int>(commitList.size())) : PAGE;
    run({}, [this, root = root, path = logPath, from, most](Work&) -> Then {
        QVariantList rows;
        for (const git::Commit& c: Repo(root).log(path, most, from)) {
            rows << commitRow(c);
        }
        return [this, rows, path, from, most] {
            if (path == logPath && (from == 0 || from == commitList.size())) {
                commitList = from == 0 ? rows : commitList + rows;
                more = rows.size() == most;
                Q_EMIT historyChanged();
            }
        };
    });
}

void GitControl::showCommit(const QString& commit) {
    fileList.clear();
    Q_EMIT commitFilesChanged();
    run({}, [this, root = root, commit](Work&) -> Then {
        QVariantList rows;
        for (const FileChange& f: Repo(root).changesOf(commit)) {
            rows << fileRow(f);
        }
        return [this, rows] {
            fileList = rows;
            Q_EMIT commitFilesChanged();
        };
    });
}

void GitControl::showChange(const QString& commit, const QString& path) {
    two.clear();
    Q_EMIT comparedChanged();
    run({}, [this, root = root, commit, path](Work&) -> Then {
        const Repo repo(root);
        const QString from = repo.nameBefore(commit, path);
        QVariantMap row = comparison(path, commit, sideAt(repo, commit + "^", from), sideAt(repo, commit, path));
        row["from"] = from == path ? QString() : from;
        return [this, row] {
            two = row;
            Q_EMIT comparedChanged();
        };
    });
}

void GitControl::showUncommitted(const QString& path) {
    two.clear();
    Q_EMIT comparedChanged();
    window.save(root, [guard = QPointer(this), this, path](bool) {  // (one that is not saved is shown as it was saved)
        if (!guard) {
            return;
        }
        run({}, [this, root = root, path](Work&) -> Then {
            return [this, row = comparison(path, {}, sideAt(Repo(root), "HEAD", path), sideOnDisk(root + u'/' + path))] {
                two = row;
                Q_EMIT comparedChanged();
            };
        });
    });
}

QString GitControl::versionFile(const QString& version, const QString& path) const {
    // Among the versions cut out of PDFs: to read only, not in "Recent", gone when the app quits
    const QFileInfo info(path);
    const QByteArray key = QCryptographicHash::hash((root + version + path).toUtf8(), QCryptographicHash::Sha1).toHex().left(16);
    const QString folder = QString::fromStdString((VersionCache::instance().folder() / ("git-" + key.toStdString())).string());
    const QString dot = info.suffix().isEmpty() ? QString() : u'.' + info.suffix();
    return folder + u'/' + info.completeBaseName() + QStringLiteral(" (%1)").arg(version) + dot;
}

void GitControl::openVersion(const QString& commit, const QString& path, bool before) {
    QUrl url = withoutLogin(shown.value("server").toString());
    asking = url;
    run(tr("Opening"), [this, root = root, commit, path, before, url, login = loginFor(url)](Work& work) -> Then {
        const Repo repo(root);
        std::optional<git::Network> network;
        if (!url.isEmpty()) {
            network.emplace(url, login, work.stopped, work.progress);  // (a big file may be on the server only)
        }
        const QString at = before ? commit + "^" : commit, name = before ? repo.nameBefore(commit, path) : path;
        const QString file = versionFile(before ? tr("before %1").arg(commit.left(7)) : commit.left(7), name);
        if (!repo.saveAt(at, name, file)) {
            throw Failure(tr("%1 was not there then.").arg(name));
        }
        repo.saveAt(at, name + ".bg.pdf", file + ".bg.pdf");  // (the PDF that belongs to notes: "x.xopp.bg.pdf")
        return [this, file, url] {
            loginWorked(url);
            window.open(file);
        };
    }, [this, commit, path, before] { openVersion(commit, path, before); });
}

void GitControl::restore(const QString& commit, const QString& path, const QString& now) {
    const QString to = now.isEmpty() ? path : now;
    const QUrl url = withoutLogin(shown.value("server").toString());
    asking = url;
    runOnFiles(tr("Restoring"), [this, root = root, commit, path, to, url, login = loginFor(url)](Work& work) -> Then {
        std::optional<git::Network> network;
        if (!url.isEmpty()) {
            network.emplace(url, login, work.stopped, work.progress);  // (a big file may be on the server only)
        }
        Repo(root).restore(commit, path, to);
        return [this, to, url] {
            loginWorked(url);
            Q_EMIT done(tr("%1 is as it was then (not committed yet)").arg(to));
        };
    }, [this, commit, path, now] { restore(commit, path, now); });
}

void GitControl::compareWithCommit(SourceDocument* document) {
    if (document && document->session() && !texts.contains(document)) {
        texts << document;
        readCommitted(document);
    }
}

void GitControl::readCommitted() {
    texts.removeIf([](const QPointer<SourceDocument>& d) { return !d || !d->session(); });
    for (const auto& document: texts) {
        readCommitted(document);
    }
}

void GitControl::readCommitted(SourceDocument* document) {
    const TextFile* file = document->session()->textFile();
    if (!file || file->path().empty()) {
        return;
    }
    run({}, [path = QString::fromStdString(file->path().string()), document = QPointer(document)](Work&) -> Then {
        std::optional<QString> text;
        try {
            const QFileInfo info(path);
            const QString folder = QFileInfo(info.path()).canonicalFilePath(), root = folder.isEmpty() ? QString() : Repo::find(folder);
            if (!root.isEmpty()) {
                const Side side = sideAt(Repo(root), "HEAD", QDir(root).relativeFilePath(folder + u'/' + info.fileName()));
                if (side.there && side.isText()) {
                    // (as the editor has it: other line ends are no changes)
                    text = QString::fromStdString(TextFile::normalized(side.bytes->toStdString()));
                }
            }
        } catch (const Failure&) {
            // (nobody asked for it: it has no marks of a commit then)
        }
        return [document, text] {
            if (document) {
                document->changes()->setCommitted(text);
            }
        };
    });
}

// --- Branches --------------------------------------------------------------------------------------------------------

void GitControl::readBranches() {
    run({}, [this, root = root](Work&) -> Then {
        QVariantList rows;
        for (const git::Branch& b: Repo(root).branches()) {
            rows << QVariantMap{{"name", b.name}, {"current", b.current}, {"onlyThere", b.onlyThere}};
        }
        return [this, rows] {
            branchList = rows;
            Q_EMIT branchesChanged();
        };
    });
}

void GitControl::switchTo(const QString& branch) {
    runOnFiles(tr("Switching"), [this, root = root, branch](Work&) -> Then {
        Repo(root).switchTo(branch);
        return [this, branch] { Q_EMIT done(tr("On the branch %1").arg(branch)); };
    });
}

void GitControl::createBranch(const QString& name) {
    run(tr("New branch"), [this, root = root, name](Work&) -> Then {
        Repo(root).createBranch(name.trimmed());
        return [this, name] {
            look();
            Q_EMIT done(tr("On the new branch %1").arg(name.trimmed()));
        };
    });
}

// --- Conflicts -------------------------------------------------------------------------------------------------------

void GitControl::showConflict(const QString& path) {
    pieceList.clear();
    Q_EMIT piecesChanged();
    run({}, [this, root = root, path](Work&) -> Then {
        QVariantList rows;
        for (const git::Piece& p: Repo(root).piecesOf(path)) {
            rows << QVariantMap{{"conflict", p.conflict}, {"same", p.same}, {"mine", p.mine}, {"theirs", p.theirs}};
        }
        return [this, rows] {
            pieceList = rows;
            Q_EMIT piecesChanged();
        };
    });
}

void GitControl::chooseSide(const QString& path, bool theirs) {
    run({}, [this, root = root, path, theirs](Work&) -> Then {
        Repo(root).choose(path, theirs);
        return [this] { look(); };
    });
}

void GitControl::chooseText(const QString& path, const QString& text) {
    run({}, [this, root = root, path, text](Work&) -> Then {
        Repo(root).choose(path, text.toUtf8());
        return [this] { look(); };
    });
}

void GitControl::openConflict(const QString& path) {
    const QUrl url = withoutLogin(shown.value("server").toString());
    asking = url;
    run(tr("Opening"), [this, root = root, path, url, login = loginFor(url)](Work& work) -> Then {
        git::Network network(url, login, work.stopped, work.progress);
        const QString file = versionFile(tr("server"), path);
        if (!Repo(root).saveSide(path, true, file)) {
            throw Failure(tr("%1 was deleted on the server.").arg(path));
        }
        return [this, mine = root + u'/' + path, file] {
            if (QFileInfo::exists(mine)) {
                window.openBeside(mine, file);
            } else {
                window.open(file);
            }
        };
    }, [this, path] { openConflict(path); });
}

void GitControl::forgetChoices() {
    run({}, [this, root = root](Work&) -> Then {
        Repo(root).forgetChoices();
        return [this] { look(); };
    });
}

void GitControl::finishMerge() {
    git::Person person;
    if (!hasPerson(person, [this] { finishMerge(); })) {
        return;
    }
    const QUrl url = withoutLogin(shown.value("server").toString());
    asking = url;
    runOnFiles(tr("Merging"), [this, root = root, person, url, login = loginFor(url)](Work& work) -> Then {
        git::Network network(url, login, work.stopped, work.progress);  // (big files of the server's)
        const git::Exchange e = Repo(root).finishMerge(person);
        return [this, e] {
            if (e.conflicts == 0) {
                exchange(true, true);
            }
        };
    }, [this] { finishMerge(); });
}

// --- What it asked for -----------------------------------------------------------------------------------------------

git::Login GitControl::loginFor(const QUrl& url) const { return logins().value(git::serverOf(url)); }

bool GitControl::canKeepLogin() const {
    const LoginStore* store = LoginStore::instance();
    return store && store->available();
}

void GitControl::findLogin(const Then& retry) {
    const QString server = git::serverOf(asking);
    const git::Login had = logins().take(server);  // (a refused one is not tried again)
    if (!canKeepLogin() || askedKeychain().contains(server) || !doing.isEmpty()) {
        askLogin(had, retry);
        return;
    }
    askedKeychain() << server;
    waitsForKeychain = true;
    doing = tr("Asking the system's keychain");
    far = -1;
    Q_EMIT stepChanged();
    LoginStore::instance()->read(server, [guard = QPointer(this), this, server, had, retry, mine = ++opening](const std::optional<git::Login>& login) {
        if (!guard || mine != opening) {
            return;
        }
        waitsForKeychain = false;
        doing.clear();
        Q_EMIT stepChanged();
        if (!login || login->password == had.password) {
            askLogin(had, retry);
            return;
        }
        logins()[server] = *login;
        if (retry) {
            retry();
        }
    });
}

void GitControl::askLogin(const git::Login& refused, const Then& retry) {
    again = retry;
    const QString host = asking.host();
    Q_EMIT loginWanted(host, refused.user, !refused.empty(), host == "github.com" || host == "bitbucket.org");
}

void GitControl::loginWorked(const QUrl& url) {
    const QString server = git::serverOf(url);
    if (!toKeep().remove(server) || !canKeepLogin() || !logins().contains(server)) {
        return;
    }
    LoginStore::instance()->write(server, logins().value(server), [guard = QPointer(this), this](const QString& problem) {
        if (guard && !problem.isEmpty()) {
            Q_EMIT done(tr("The login could not be put into the system's keychain (%1). It is kept until the app is closed.").arg(problem));
        }
    });
}

void GitControl::forgetLogin() {
    const QUrl url = Repo::asHttps(shown.value("server").toString());
    const QString server = git::serverOf(url);
    logins().remove(server);
    toKeep().remove(server);
    const auto said = [guard = QPointer(this), this, host = url.host()](const QString& problem) {
        if (guard && problem.isEmpty()) {
            Q_EMIT done(tr("The login for %1 is forgotten").arg(host));
        } else if (guard) {
            Q_EMIT failed(tr("The login for %1 could not be taken out of the system's keychain: %2").arg(host, problem));
        }
    };
    if (canKeepLogin()) {
        LoginStore::instance()->remove(server, said);
    } else {
        said({});
    }
}

void GitControl::giveLogin(const QString& user, const QString& password, bool keep) {
    const QString server = git::serverOf(asking);
    // (GitHub and GitLab take a token with any name)
    logins()[server] = {user.trimmed().isEmpty() ? QStringLiteral("token") : user.trimmed(), password.trimmed()};
    if (keep) {
        toKeep() << server;
    } else {
        toKeep().remove(server);
        if (canKeepLogin()) {
            LoginStore::instance()->remove(server, [](const QString&) {});  // (an older one would come back after the next start)
        }
    }
    if (const Then then = std::exchange(again, nullptr)) {
        then();
    }
}

void GitControl::givePerson(const QString& name, const QString& email) {
    window.keepPerson({name.trimmed(), email.trimmed()});
    if (const Then then = std::exchange(again, nullptr)) {
        then();
    }
}

QString GitControl::tokenPage(const QString& host) const {
    return host == "github.com"      ? QStringLiteral("https://github.com/settings/tokens/new?scopes=repo&description=xournal-qt")
           : host == "gitlab.com"    ? QStringLiteral("https://gitlab.com/-/user_settings/personal_access_tokens")
           : host == "codeberg.org"  ? QStringLiteral("https://codeberg.org/user/settings/applications")
           : host == "bitbucket.org" ? QStringLiteral("https://id.atlassian.com/manage-profile/security/api-tokens")
                                     : QString();
}

void GitControl::openTokenPage(const QString& host) const {
    if (const QString page = tokenPage(host); !page.isEmpty()) {
        SystemApps::instance().openWebAddress(QUrl(page));
    }
}

}  // namespace xqt
