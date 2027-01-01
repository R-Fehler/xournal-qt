#include "GitRepo.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <algorithm>
#include <git2.h>
#include <map>
#include <mutex>
#include <set>
#include <utility>

namespace xqt::git {

namespace {
constexpr const char* CHOICES = "xournal-qt-merge.json";
constexpr qint64 PIECE = 256 * 1024;   ///< of a file that is copied (bytes)
constexpr unsigned short MARKER = 60;  ///< letters of a conflict's marks: no text has such lines by itself

QString tr(const char* text) { return QCoreApplication::translate("Git", text); }

[[noreturn]] void fail(int code) {
    if (Network* n = Network::current(); n && n->trouble) {
        const Failure e = *std::exchange(n->trouble, nullptr);
        throw e;
    }
    const git_error* e = git_error_last();
    const QString says = e && e->message ? QString::fromUtf8(e->message) : QString();
    switch (code) {
        case GIT_ENONFASTFORWARD:
            throw Failure(Failure::Kind::Behind, tr("The server has commits that are not here yet."));
        case GIT_ELOCKED:
            throw Failure(tr("Another git program is using this repository now (or broke off: then .git/index.lock can be deleted)."));
        case GIT_EOWNER:
            throw Failure(tr("This folder belongs to another user of the computer; git does not open it."));
        case GIT_EAUTH:
            throw Failure(Failure::Kind::Login, says);
        default:
            throw Failure(tr("Git: %1").arg(says));
    }
}
void check(int code) {
    if (code < 0) {
        fail(code);
    }
}

template <auto Free>
struct Freed {
    template <typename T>
    void operator()(T* p) const { Free(p); }
};
template <typename T, auto Free>
using Ptr = std::unique_ptr<T, Freed<Free>>;
using CommitPtr = Ptr<git_commit, git_commit_free>;
using TreePtr = Ptr<git_tree, git_tree_free>;
using IndexPtr = Ptr<git_index, git_index_free>;
using RefPtr = Ptr<git_reference, git_reference_free>;
using RemotePtr = Ptr<git_remote, git_remote_free>;
using BlobPtr = Ptr<git_blob, git_blob_free>;
using DiffPtr = Ptr<git_diff, git_diff_free>;
using WalkPtr = Ptr<git_revwalk, git_revwalk_free>;
using EntryPtr = Ptr<git_tree_entry, git_tree_entry_free>;
using SignaturePtr = Ptr<git_signature, git_signature_free>;
using StatusPtr = Ptr<git_status_list, git_status_list_free>;
using ConfigPtr = Ptr<git_config, git_config_free>;

/// A libgit2 function that gives an object
template <typename P, typename F>
P made(F&& f) {
    typename P::pointer p = nullptr;
    check(f(&p));
    return P(p);
}
/// … or nothing where there is none
template <typename P, typename F>
P maybe(F&& f) {
    typename P::pointer p = nullptr;
    const int code = f(&p);
    if (code == GIT_ENOTFOUND || code == GIT_EUNBORNBRANCH) {
        return nullptr;
    }
    check(code);
    return P(p);
}

QString hex(const git_oid& id) {
    char text[GIT_OID_SHA1_HEXSIZE + 1];
    return QString::fromLatin1(git_oid_tostr(text, sizeof text, &id));
}
git_oid oidOf(const QString& hexId) {
    git_oid id;
    check(git_oid_fromstr(&id, hexId.toLatin1().constData()));
    return id;
}

CommitPtr headOf(git_repository* repo) {
    const auto head = maybe<RefPtr>([&](auto** out) { return git_repository_head(out, repo); });
    if (!head) {
        return nullptr;
    }
    return made<CommitPtr>([&](auto** out) { return git_reference_peel(reinterpret_cast<git_object**>(out), head.get(), GIT_OBJECT_COMMIT); });
}
CommitPtr commitAt(git_repository* repo, const QString& name) {
    return made<CommitPtr>([&](auto** out) {
        git_object* o = nullptr;
        const int code = git_revparse_single(&o, repo, name.toUtf8().constData());
        if (code < 0) {
            return code;
        }
        const int peeled = git_object_peel(reinterpret_cast<git_object**>(out), o, GIT_OBJECT_COMMIT);
        git_object_free(o);
        return peeled;
    });
}
TreePtr treeOf(const git_commit* commit) {
    return commit ? made<TreePtr>([&](auto** out) { return git_commit_tree(out, commit); }) : nullptr;
}
/// The name of the branch, also if it has no commit yet ("": a single commit is checked out)
QString branchOf(git_repository* repo) {
    const auto head = maybe<RefPtr>([&](auto** out) { return git_reference_lookup(out, repo, "HEAD"); });
    const char* target = head ? git_reference_symbolic_target(head.get()) : nullptr;
    const QString name = QString::fromUtf8(target ? target : "");
    return name.startsWith(QLatin1String("refs/heads/")) ? name.mid(11) : QString();
}
QByteArray remoteName(git_repository* repo) {
    git_buf name = GIT_BUF_INIT;
    const QByteArray branch = ("refs/heads/" + branchOf(repo)).toUtf8();
    if (git_branch_upstream_remote(&name, repo, branch.constData()) == 0) {
        const QByteArray own(name.ptr);
        git_buf_dispose(&name);
        if (own != ".") {
            return own;
        }
    }
    git_strarray all = {nullptr, 0};
    check(git_remote_list(&all, repo));
    QByteArray first;
    for (size_t i = 0; i < all.count; ++i) {
        if (first.isEmpty() || qstrcmp(all.strings[i], "origin") == 0) {
            first = all.strings[i];
        }
    }
    git_strarray_dispose(&all);
    return first;
}
RemotePtr remoteOf(git_repository* repo) {
    const QByteArray name = remoteName(repo);
    return name.isEmpty() ? nullptr : maybe<RemotePtr>([&](auto** out) { return git_remote_lookup(out, repo, name.constData()); });
}
/// The server's branch for this one, as it was last seen: the one it follows, or that of its name
RefPtr upstreamOf(git_repository* repo) {
    const QString branch = branchOf(repo);
    if (branch.isEmpty()) {
        return nullptr;
    }
    git_buf name = GIT_BUF_INIT;
    if (git_branch_upstream_name(&name, repo, ("refs/heads/" + branch).toUtf8().constData()) == 0) {
        const QByteArray full(name.ptr);
        git_buf_dispose(&name);
        return maybe<RefPtr>([&](auto** out) { return git_reference_lookup(out, repo, full.constData()); });
    }
    const QByteArray remote = remoteName(repo);
    if (remote.isEmpty()) {
        return nullptr;
    }
    const QByteArray full = "refs/remotes/" + remote + '/' + branch.toUtf8();
    return maybe<RefPtr>([&](auto** out) { return git_reference_lookup(out, repo, full.constData()); });
}
CommitPtr commitOf(const git_reference* ref) {
    return ref ? made<CommitPtr>([&](auto** out) { return git_reference_peel(reinterpret_cast<git_object**>(out), ref, GIT_OBJECT_COMMIT); }) : nullptr;
}

SignaturePtr signatureOf(const Person& p) {
    if (!p.complete()) {
        throw Failure(Failure::Kind::Person, tr("A commit needs a name and an email address."));
    }
    return made<SignaturePtr>([&](auto** out) { return git_signature_now(out, p.name.toUtf8().constData(), p.email.toUtf8().constData()); });
}

DiffPtr diffOf(git_repository* repo, const git_tree* from, const git_tree* to) {
    git_diff_options options = GIT_DIFF_OPTIONS_INIT;
    options.flags = GIT_DIFF_IGNORE_SUBMODULES | GIT_DIFF_INCLUDE_TYPECHANGE | GIT_DIFF_SKIP_BINARY_CHECK;
    return made<DiffPtr>([&](auto** out) {
        return git_diff_tree_to_tree(out, repo, const_cast<git_tree*>(from), const_cast<git_tree*>(to), &options);
    });
}

/// Files that are gone and files that are new in a diff become renamed ones where they are alike by half or more. (A file
/// packed as a whole, such as a .xopp, is alike only if it was not changed.)
void findRenames(git_diff* diff, unsigned more = 0) {
    git_diff_find_options options = GIT_DIFF_FIND_OPTIONS_INIT;
    options.flags = GIT_DIFF_FIND_RENAMES | more;
    check(git_diff_find_similar(diff, &options));
}
/// What `file` was called on the other side of a diff with its renames found ("": it was not renamed)
QByteArray oldNameIn(const git_diff* diff, const QByteArray& file) {
    for (size_t i = 0; i < git_diff_num_deltas(diff); ++i) {
        const git_diff_delta* d = git_diff_get_delta(diff, i);
        if (d->status == GIT_DELTA_RENAMED && file == d->new_file.path) {
            return d->old_file.path;
        }
    }
    return {};
}

/// The pointer of Git LFS that a blob is
std::optional<lfs::Pointer> pointerOf(git_repository* repo, const git_oid& id) {
    const auto odb = made<Ptr<git_odb, git_odb_free>>([&](auto** out) { return git_repository_odb(out, repo); });
    size_t size = 0;
    git_object_t type = GIT_OBJECT_INVALID;
    if (git_odb_read_header(&size, &type, odb.get(), &id) < 0 || type != GIT_OBJECT_BLOB || size > static_cast<size_t>(lfs::LONGEST)) {
        return std::nullopt;
    }
    const auto blob = made<BlobPtr>([&](auto** out) { return git_blob_lookup(out, repo, &id); });
    return lfs::read({static_cast<const char*>(git_blob_rawcontent(blob.get())), static_cast<qsizetype>(git_blob_rawsize(blob.get()))});
}
/// The big files that `to` has and `from` does not
void addPointers(git_repository* repo, const git_tree* from, const git_tree* to, std::vector<lfs::Pointer>& all) {
    const auto diff = diffOf(repo, from, to);
    for (size_t i = 0; i < git_diff_num_deltas(diff.get()); ++i) {
        const git_diff_delta* d = git_diff_get_delta(diff.get(), i);
        if (d->status != GIT_DELTA_DELETED) {
            if (const auto p = pointerOf(repo, d->new_file.id); p && std::find(all.begin(), all.end(), *p) == all.end()) {
                all.push_back(*p);
            }
        }
    }
}

/// How many commits `of` has that `than` does not
int countBeyond(git_repository* repo, const git_commit* of, const git_commit* than) {
    size_t ahead = 0, behind = 0;
    if (!of) {
        return 0;
    }
    if (!than) {
        const auto walk = made<WalkPtr>([&](auto** out) { return git_revwalk_new(out, repo); });
        check(git_revwalk_push(walk.get(), git_commit_id(of)));
        git_oid id;
        int n = 0;
        while (git_revwalk_next(&id, walk.get()) == 0) {
            ++n;
        }
        return n;
    }
    check(git_graph_ahead_behind(&ahead, &behind, repo, git_commit_id(of), git_commit_id(than)));
    return static_cast<int>(ahead);
}

QString fromBlob(const git_blob* blob) {
    return QString::fromUtf8(static_cast<const char*>(git_blob_rawcontent(blob)), static_cast<qsizetype>(git_blob_rawsize(blob)));
}

/// Options that send libgit2's progress to the network, and stop when it is stopped
int transferred(const git_indexer_progress* p, void*) {
    const Network* n = Network::current();
    n->progress(tr("Receiving"), p->received_objects, p->total_objects);
    return n->cancelled() ? GIT_EUSER : 0;
}
int refused(const char*, const char* status, void*) {
    if (!status) {
        return 0;
    }
    const QString why = QString::fromUtf8(status);
    const bool behind = why.contains(QLatin1String("non-fast-forward")) || why.contains(QLatin1String("fetch first"));
    Network::current()->trouble = std::make_unique<Failure>(
            behind ? Failure::Kind::Behind : Failure::Kind::Other,
            behind ? tr("The server has commits that are not here yet.") : tr("The server did not take the commits: %1").arg(why));
    return GIT_EUSER;
}
void connectTo(git_remote_callbacks& callbacks) {
    callbacks.transfer_progress = transferred;
    callbacks.push_update_reference = refused;
}

/// What git does with the files by .gitattributes before it stores them: "" , "lfs", or a program's (git-crypt, …)
QByteArray filterOf(git_repository* repo, const QString& path) {
    const char* value = nullptr;
    check(git_attr_get(&value, repo, GIT_ATTR_CHECK_FILE_THEN_INDEX, path.toUtf8().constData(), "filter"));
    return git_attr_value(value) == GIT_ATTR_VALUE_STRING ? QByteArray(value) : QByteArray();
}

bool isText(git_repository* repo, const git_index_entry* e) {
    if (!e) {
        return false;
    }
    const auto blob = made<BlobPtr>([&](auto** out) { return git_blob_lookup(out, repo, &e->id); });
    const QByteArray start(static_cast<const char*>(git_blob_rawcontent(blob.get())), static_cast<qsizetype>(std::min<git_object_size_t>(git_blob_rawsize(blob.get()), lfs::LONGEST)));
    return !git_blob_is_binary(blob.get()) && !lfs::read(start);
}

void collectInTheWay(QStringList& files, git_checkout_options& options) {
    options.notify_flags = GIT_CHECKOUT_NOTIFY_CONFLICT;
    options.notify_payload = &files;
    options.notify_cb = [](git_checkout_notify_t, const char* path, const git_diff_file*, const git_diff_file*, const git_diff_file*, void* list) {
        static_cast<QStringList*>(list)->append(QString::fromUtf8(path));
        return 0;
    };
}
}  // namespace

// --- Opening ------------------------------------------------------------------------------------------------------------------

void Repo::setUp() {
    static std::once_flag once;
    std::call_once(once, [] {
        git_libgit2_init();
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
        // (a phone's shared folders belong to the system there; nobody else has an account on it)
        git_libgit2_opts(GIT_OPT_SET_OWNER_VALIDATION, 0);
#endif
        registerTransport();
        lfs::registerFilter();
    });
}

QString Repo::find(const QString& folder) {
    setUp();
    git_buf path = GIT_BUF_INIT;
    if (git_repository_discover(&path, folder.toUtf8().constData(), 0, nullptr) < 0) {
        return {};
    }
    const QString found = QString::fromUtf8(path.ptr);
    git_buf_dispose(&path);
    git_repository* r = nullptr;
    if (git_repository_open(&r, found.toUtf8().constData()) < 0) {
        return {};
    }
    const char* work = git_repository_workdir(r);
    const QString root = work ? QDir::cleanPath(QString::fromUtf8(work)) : QString();
    git_repository_free(r);
    return root;
}

Repo::Repo(const QString& root) {
    setUp();
    check(git_repository_open(&repo, root.toUtf8().constData()));
}
Repo::Repo(Repo&& other) noexcept: repo(std::exchange(other.repo, nullptr)) {}
Repo::~Repo() { git_repository_free(repo); }

QString Repo::root() const { return QDir::cleanPath(QString::fromUtf8(git_repository_workdir(repo))); }

Repo Repo::init(const QString& folder) {
    setUp();
    git_repository_init_options options = GIT_REPOSITORY_INIT_OPTIONS_INIT;
    options.flags = GIT_REPOSITORY_INIT_NO_REINIT | GIT_REPOSITORY_INIT_MKPATH;
    options.initial_head = "main";
    git_repository* r = nullptr;
    check(git_repository_init_ext(&r, folder.toUtf8().constData(), &options));
    return Repo(r);
}

int Repo::clone(const QUrl& url, const QString& folder, Network& network) {
    setUp();
    git_clone_options options = GIT_CLONE_OPTIONS_INIT;
    options.checkout_opts.checkout_strategy = GIT_CHECKOUT_NONE;  // (the big files first)
    connectTo(options.fetch_opts.callbacks);
    network.progress(tr("Connecting"), 0, 0);
    git_repository* r = nullptr;
    check(git_clone(&r, url.toString(QUrl::RemoveUserInfo).toUtf8().constData(), folder.toUtf8().constData(), &options));
    Repo repo(r);
    const auto head = headOf(r);
    if (!head) {
        return 0;  // (nothing in it yet)
    }
    const auto tree = treeOf(head.get());
    const int missing = repo.fetchBigFiles(nullptr, tree.get());
    network.progress(tr("Writing the files"), 0, 0);
    git_checkout_options all = GIT_CHECKOUT_OPTIONS_INIT;
    all.checkout_strategy = GIT_CHECKOUT_FORCE;
    check(git_checkout_tree(r, reinterpret_cast<const git_object*>(tree.get()), &all));
    return missing;
}

/// Here and there together, in memory
struct Repo::Merge {
    CommitPtr ours, theirs;
    IndexPtr index;
    std::vector<Conflict> conflicts;
    /// A file's versions: before, here, there (nullptr: none)
    struct Sides {
        const git_index_entry *before = nullptr, *mine = nullptr, *theirs = nullptr;
    };
    Sides sidesOf(const QString& path) const {
        Sides s;
        check(git_index_conflict_get(&s.before, &s.mine, &s.theirs, index.get(), path.toUtf8().constData()));
        return s;
    }
    static QString idOf(const git_index_entry* e) { return e ? hex(e->id) : QString(); }
};

// --- What is there ------------------------------------------------------------------------------------------------------------

State Repo::state() const {
    State s;
    s.root = root();
    s.branch = branchOf(repo);
    const auto head = headOf(repo);
    s.head = head ? hex(*git_commit_id(head.get())) : QString();
    if (const auto remote = remoteOf(repo)) {
        const QString address = QString::fromUtf8(git_remote_url(remote.get()));
        const QUrl url(address);
        s.remote = url.scheme().isEmpty() || url.userInfo().isEmpty() ? address : url.toString(QUrl::RemoveUserInfo);
    }
    const auto there = commitOf(upstreamOf(repo).get());
    s.known = there != nullptr;
    s.ahead = s.remote.isEmpty() ? 0 : countBeyond(repo, head.get(), there.get());
    s.behind = there ? countBeyond(repo, there.get(), head.get()) : 0;
    s.canUndo = head && git_commit_parentcount(head.get()) == 1 && (!there || s.ahead > 0);
    switch (git_repository_state(repo)) {
        case GIT_REPOSITORY_STATE_NONE:
            break;
        case GIT_REPOSITORY_STATE_MERGE:
            s.busy = tr("A merge was begun in another git program. Finish it there first.");
            break;
        default:
            s.busy = tr("Something was begun in another git program (a rebase, a revert, …). Finish it there first.");
    }

    git_status_options options = GIT_STATUS_OPTIONS_INIT;
    options.show = GIT_STATUS_SHOW_INDEX_AND_WORKDIR;
    options.flags = GIT_STATUS_OPT_INCLUDE_UNTRACKED | GIT_STATUS_OPT_RECURSE_UNTRACKED_DIRS | GIT_STATUS_OPT_EXCLUDE_SUBMODULES |
                    GIT_STATUS_OPT_UPDATE_INDEX;
    const auto list = made<StatusPtr>([&](auto** out) { return git_status_list_new(out, repo, &options); });
    for (size_t i = 0; i < git_status_list_entrycount(list.get()); ++i) {
        const git_status_entry* e = git_status_byindex(list.get(), i);
        const git_diff_delta* d = e->index_to_workdir ? e->index_to_workdir : e->head_to_index;
        const QString path = QString::fromUtf8(d->new_file.path ? d->new_file.path : d->old_file.path);
        if (path.endsWith(u'/')) {
            continue;  // (a repository in this one)
        }
        const unsigned st = e->status;
        const bool isNew = st & (GIT_STATUS_WT_NEW | GIT_STATUS_INDEX_NEW), gone = st & (GIT_STATUS_WT_DELETED | GIT_STATUS_INDEX_DELETED);
        if (isNew && gone && !(st & GIT_STATUS_WT_NEW)) {
            continue;  // (added for a commit elsewhere, deleted since)
        }
        const bool changed = (st & GIT_STATUS_INDEX_DELETED) && (st & GIT_STATUS_WT_NEW);
        s.files.push_back({path, changed ? FileChange::Kind::Changed : isNew ? FileChange::Kind::New : gone ? FileChange::Kind::Deleted : FileChange::Kind::Changed});
    }

    QFile attributes(s.root + QStringLiteral("/.gitattributes"));
    s.lfs = attributes.open(QIODevice::ReadOnly) && attributes.readAll().contains("filter=lfs");
    if (const auto m = s.behind > 0 && s.ahead > 0 ? mergeWithServer() : nullptr) {
        s.conflicts = m->conflicts;
    }
    return s;
}

Person Repo::person() const {
    const auto config = made<ConfigPtr>([&](auto** out) { return git_repository_config_snapshot(out, repo); });
    Person p;
    const char* value = nullptr;
    if (git_config_get_string(&value, config.get(), "user.name") == 0) {
        p.name = QString::fromUtf8(value);
    }
    if (git_config_get_string(&value, config.get(), "user.email") == 0) {
        p.email = QString::fromUtf8(value);
    }
    return p;
}

std::vector<Commit> Repo::log(const QString& path, int most, int skip) const {
    std::vector<Commit> list;
    const auto head = headOf(repo);
    if (!head) {
        return list;
    }
    // Those the server does not have
    std::set<QString> own;
    const bool served = remoteOf(repo) != nullptr;
    if (served) {
        const auto walk = made<WalkPtr>([&](auto** out) { return git_revwalk_new(out, repo); });
        check(git_revwalk_push_head(walk.get()));
        check(git_revwalk_hide_glob(walk.get(), "refs/remotes/*"));
        git_oid id;
        while (git_revwalk_next(&id, walk.get()) == 0) {
            own.insert(hex(id));
        }
    }
    struct Entry {
        git_oid id;
        bool isFile;
    };
    const auto entryIn = [&](const git_commit* c, const QByteArray& name) -> std::optional<Entry> {
        const auto tree = treeOf(c);
        const auto e = maybe<EntryPtr>([&](auto** out) { return git_tree_entry_bypath(out, tree.get(), name.constData()); });
        return e ? std::optional(Entry{*git_tree_entry_id(e.get()), git_tree_entry_type(e.get()) == GIT_OBJECT_BLOB}) : std::nullopt;
    };
    const auto same = [](const std::optional<Entry>& a, const std::optional<Entry>& b) { return a && b ? git_oid_equal(&a->id, &b->id) == 1 : !a && !b; };
    // What the file is called in each commit that is still to come: its name in the commit after it, or what it was renamed
    // from there. (Each commit comes before its parents, so this is right beside merges, too.)
    std::map<QString, QByteArray> names;
    if (!path.isEmpty()) {
        QByteArray name = path.toUtf8();
        if (!entryIn(head.get(), name) && QFileInfo(root() + u'/' + path).isFile()) {
            // Renamed, and that is not committed yet
            git_diff_options options = GIT_DIFF_OPTIONS_INIT;
            options.flags = GIT_DIFF_IGNORE_SUBMODULES | GIT_DIFF_INCLUDE_UNTRACKED | GIT_DIFF_RECURSE_UNTRACKED_DIRS;
            const auto tree = treeOf(head.get());
            const auto diff = made<DiffPtr>([&](auto** out) { return git_diff_tree_to_workdir_with_index(out, repo, tree.get(), &options); });
            findRenames(diff.get(), GIT_DIFF_FIND_FOR_UNTRACKED);
            if (const QByteArray old = oldNameIn(diff.get(), name); !old.isEmpty()) {
                name = old;
            }
        }
        names.emplace(hex(*git_commit_id(head.get())), name);
    }
    const auto walk = made<WalkPtr>([&](auto** out) { return git_revwalk_new(out, repo); });
    check(git_revwalk_sorting(walk.get(), GIT_SORT_TOPOLOGICAL | GIT_SORT_TIME));
    check(git_revwalk_push_head(walk.get()));
    git_oid id;
    while (static_cast<int>(list.size()) < most && git_revwalk_next(&id, walk.get()) == 0) {
        const auto c = made<CommitPtr>([&](auto** out) { return git_commit_lookup(out, repo, &id); });
        const unsigned parents = git_commit_parentcount(c.get());
        QByteArray name;
        if (!path.isEmpty()) {
            const auto known = names.extract(hex(id));
            name = known ? known.mapped() : path.toUtf8();
            // (a merge that took one side's file as it is did not change it)
            const auto now = entryIn(c.get(), name);
            bool changed = parents > 0 || now;
            for (unsigned i = 0; i < parents; ++i) {
                const auto parent = made<CommitPtr>([&](auto** out) { return git_commit_parent(out, c.get(), i); });
                const auto before = entryIn(parent.get(), name);
                QByteArray old;
                if (now && now->isFile && !before) {
                    const auto from = treeOf(parent.get()), to = treeOf(c.get());
                    const auto diff = diffOf(repo, from.get(), to.get());
                    findRenames(diff.get());
                    old = oldNameIn(diff.get(), name);
                }
                names.emplace(hex(*git_commit_id(parent.get())), old.isEmpty() ? name : old);
                changed = changed && !same(now, before);
            }
            if (!changed) {
                continue;
            }
        }
        if (skip-- > 0) {
            continue;
        }
        const git_signature* who = git_commit_author(c.get());
        const char* body = git_commit_body(c.get());
        Commit entry;
        entry.id = hex(id);
        entry.title = QString::fromUtf8(git_commit_summary(c.get()));
        entry.text = QString::fromUtf8(body ? body : "");
        entry.author = {QString::fromUtf8(who->name), QString::fromUtf8(who->email)};
        entry.when = QDateTime::fromSecsSinceEpoch(who->when.time);
        entry.pushed = served && !own.count(entry.id);
        entry.merge = parents > 1;
        entry.path = QString::fromUtf8(name);
        list.push_back(std::move(entry));
    }
    return list;
}

std::vector<FileChange> Repo::changesOf(const QString& id) const {
    const auto c = commitAt(repo, id);
    const auto parent = git_commit_parentcount(c.get()) ? made<CommitPtr>([&](auto** out) { return git_commit_parent(out, c.get(), 0); }) : nullptr;
    const auto before = treeOf(parent.get()), after = treeOf(c.get());
    const auto diff = diffOf(repo, before.get(), after.get());
    findRenames(diff.get());
    std::vector<FileChange> list;
    for (size_t i = 0; i < git_diff_num_deltas(diff.get()); ++i) {
        const git_diff_delta* d = git_diff_get_delta(diff.get(), i);
        list.push_back({QString::fromUtf8(d->new_file.path ? d->new_file.path : d->old_file.path),
                        d->status == GIT_DELTA_ADDED     ? FileChange::Kind::New
                        : d->status == GIT_DELTA_DELETED ? FileChange::Kind::Deleted
                        : d->status == GIT_DELTA_RENAMED ? FileChange::Kind::Renamed
                                                         : FileChange::Kind::Changed,
                        d->status == GIT_DELTA_RENAMED ? QString::fromUtf8(d->old_file.path) : QString()});
    }
    return list;
}

QString Repo::nameBefore(const QString& commit, const QString& path) const {
    for (const FileChange& f: changesOf(commit)) {
        if (f.path == path && f.kind == FileChange::Kind::Renamed) {
            return f.from;
        }
    }
    return path;
}

QString Repo::bigFile(const lfs::Pointer& pointer) const {
    if (!lfs::has(repo, pointer)) {
        Network* n = Network::current();
        if (!n) {
            throw Failure(Failure::Kind::Network, tr("This version of the file is only on the server."));
        }
        if (lfs::download(repo, *n, lfs::serverOf(repo, remoteUrl()), {pointer}) > 0) {
            throw Failure(tr("The server does not have this version of the file any more."));
        }
    }
    return lfs::fileOf(repo, pointer);
}

QByteArray Repo::contentOf(const git_oid& id, const QString& path) const {
    if (const auto p = pointerOf(repo, id)) {
        QFile file(bigFile(*p));
        if (!file.open(QIODevice::ReadOnly)) {
            throw Failure(tr("The file could not be read: %1").arg(file.errorString()));
        }
        return file.readAll();
    }
    const auto blob = made<BlobPtr>([&](auto** out) { return git_blob_lookup(out, repo, &id); });
    git_buf out = GIT_BUF_INIT;
    git_blob_filter_options options = GIT_BLOB_FILTER_OPTIONS_INIT;
    options.flags = 0;  // (by default nothing comes back for what is not text)
    check(git_blob_filter(&out, blob.get(), path.toUtf8().constData(), &options));
    const QByteArray bytes(out.ptr, static_cast<qsizetype>(out.size));
    git_buf_dispose(&out);
    return bytes;
}

void Repo::save(const git_oid& id, const QString& path, const QString& file) const {
    const auto pointer = pointerOf(repo, id);
    QFile from(pointer ? bigFile(*pointer) : QString());
    if (pointer && !from.open(QIODevice::ReadOnly)) {
        throw Failure(tr("The file could not be read: %1").arg(from.errorString()));
    }
    QByteArray piece = pointer ? from.read(PIECE) : contentOf(id, path);
    QDir().mkpath(QFileInfo(file).path());
    QSaveFile to(file);
    bool good = to.open(QIODevice::WriteOnly);
    while (good && !piece.isEmpty()) {
        good = to.write(piece) == piece.size();
        piece = pointer ? from.read(PIECE) : QByteArray();
    }
    if (pointer && from.error() != QFileDevice::NoError) {
        throw Failure(tr("The file could not be read: %1").arg(from.errorString()));
    }
    if (!good || !to.commit()) {
        throw Failure(tr("The file could not be written: %1").arg(to.errorString()));
    }
}

std::optional<git_oid> Repo::blobAt(const QString& id, const QString& path) const {
    git_object* o = nullptr;
    const int code = git_revparse_single(&o, repo, id.toUtf8().constData());
    if (code == GIT_ENOTFOUND) {
        return std::nullopt;  // (before the first commit)
    }
    check(code);
    git_object_free(o);
    const auto tree = treeOf(commitAt(repo, id).get());
    const auto e = maybe<EntryPtr>([&](auto** out) { return git_tree_entry_bypath(out, tree.get(), path.toUtf8().constData()); });
    return e && git_tree_entry_type(e.get()) == GIT_OBJECT_BLOB ? std::optional(*git_tree_entry_id(e.get())) : std::nullopt;
}

std::optional<QByteArray> Repo::fileAt(const QString& id, const QString& path) const {
    const auto blob = blobAt(id, path);
    return blob ? std::optional(contentOf(*blob, path)) : std::nullopt;
}

std::optional<qint64> Repo::sizeAt(const QString& id, const QString& path) const {
    const auto blob = blobAt(id, path);
    if (!blob) {
        return std::nullopt;
    }
    if (const auto p = pointerOf(repo, *blob)) {
        return p->size;
    }
    size_t size = 0;
    git_object_t type = GIT_OBJECT_INVALID;
    const auto odb = made<Ptr<git_odb, git_odb_free>>([&](auto** out) { return git_repository_odb(out, repo); });
    check(git_odb_read_header(&size, &type, odb.get(), &*blob));
    return static_cast<qint64>(size);
}

bool Repo::saveAt(const QString& id, const QString& path, const QString& file) const {
    const auto blob = blobAt(id, path);
    if (blob) {
        save(*blob, path, file);
    }
    return blob.has_value();
}

// --- Commits ------------------------------------------------------------------------------------------------------------------

void Repo::mustBeIdle() const {
    if (git_repository_state(repo) != GIT_REPOSITORY_STATE_NONE) {
        throw Failure(tr("Something was begun in another git program (a merge, a rebase, …). Finish it there first."));
    }
}

QString Repo::commit(const QStringList& paths, const QString& message, const Person& person) {
    mustBeIdle();
    const auto who = signatureOf(person);
    if (message.trimmed().isEmpty()) {
        throw Failure(tr("A commit needs a message."));
    }
    QStringList foreign;
    for (const QString& p: paths) {
        const QByteArray filter = filterOf(repo, p);
        if (!filter.isEmpty() && filter != "lfs") {
            foreign << p + QStringLiteral(" (") + QString::fromUtf8(filter) + u')';
        }
    }
    if (!foreign.isEmpty()) {
        // (git-crypt: it would be stored readable)
        throw Failure(tr("These files go through a program before git stores them, which this app does not run. Commit them with git itself: %1")
                              .arg(foreign.join(QStringLiteral(", "))));
    }
    const auto index = made<IndexPtr>([&](auto** out) { return git_repository_index(out, repo); });
    check(git_index_read(index.get(), 0));
    // The commit is the last one with these files; what was added for a commit elsewhere stays so
    const auto head = headOf(repo);
    const auto next = made<IndexPtr>([&](auto** out) { return git_index_new(out); });
    if (head) {
        check(git_index_read_tree(next.get(), treeOf(head.get()).get()));
    }
    for (const QString& p: paths) {
        const QByteArray path = p.toUtf8();
        const QFileInfo file(root() + u'/' + p);
        if (file.exists() || file.isSymLink()) {
            check(git_index_add_bypath(index.get(), path.constData()));
            check(git_index_add(next.get(), git_index_get_bypath(index.get(), path.constData(), 0)));
        } else {
            git_index_remove_bypath(index.get(), path.constData());
            git_index_remove_bypath(next.get(), path.constData());
        }
    }
    git_oid treeId, id;
    check(git_index_write_tree_to(&treeId, next.get(), repo));
    if (head && git_oid_equal(git_commit_tree_id(head.get()), &treeId)) {
        check(git_index_write(index.get()));
        throw Failure(tr("There is nothing to commit in these files."));
    }
    const auto tree = made<TreePtr>([&](auto** out) { return git_tree_lookup(out, repo, &treeId); });
    const git_commit* parent = head.get();
    check(git_commit_create(&id, repo, "HEAD", who.get(), who.get(), nullptr, (message.trimmed() + u'\n').toUtf8().constData(), tree.get(), head ? 1 : 0, &parent));
    check(git_index_write(index.get()));
    return hex(id);
}

void Repo::restore(const QString& commit, const QString& path, const QString& to) {
    mustBeIdle();
    const QString file = root() + u'/' + (to.isEmpty() ? path : to);
    if (!saveAt(commit, path, file)) {
        QFile::remove(file);
    }
}

QStringList Repo::discard(const QStringList& paths) {
    mustBeIdle();
    const auto head = headOf(repo);
    const auto tree = treeOf(head.get());
    const auto index = made<IndexPtr>([&](auto** out) { return git_repository_index(out, repo); });
    QStringList added;
    std::vector<QByteArray> names;
    for (const QString& p: paths) {
        const QByteArray path = p.toUtf8();
        const auto e = tree ? maybe<EntryPtr>([&](auto** out) { return git_tree_entry_bypath(out, tree.get(), path.constData()); }) : nullptr;
        if (e) {
            names.push_back(path);
        } else {
            added << p;
            git_index_remove_bypath(index.get(), path.constData());
        }
    }
    check(git_index_write(index.get()));
    if (!names.empty()) {
        std::vector<char*> list;
        for (QByteArray& n: names) {
            list.push_back(n.data());
        }
        git_checkout_options options = GIT_CHECKOUT_OPTIONS_INIT;
        options.checkout_strategy = GIT_CHECKOUT_FORCE | GIT_CHECKOUT_DISABLE_PATHSPEC_MATCH;
        options.paths = {list.data(), list.size()};
        check(git_checkout_tree(repo, reinterpret_cast<const git_object*>(tree.get()), &options));
    }
    return added;
}

namespace {
/// A name as it stands in a .gitignore: nothing in it means more than itself
QString literal(const QString& name) {
    QString out;
    for (const QChar c: name) {
        if (c == u'\\' || c == u'*' || c == u'?' || c == u'[') {
            out += u'\\';
        }
        out += c;
    }
    if (out.endsWith(u' ')) {  // (else it does not count)
        out.insert(out.size() - 1, u'\\');
    }
    return out;
}
}  // namespace

void Repo::ignore(const QString& path, Ignored what) {
    const QString folder = path.left(std::max<qsizetype>(0, path.lastIndexOf(u'/'))), suffix = QFileInfo(path).suffix();
    if ((what == Ignored::Kind && suffix.isEmpty()) || (what == Ignored::Folder && folder.isEmpty())) {
        throw Failure(tr("%1 cannot be ignored in this way.").arg(path));
    }
    const QString line = what == Ignored::Kind     ? QStringLiteral("*.") + literal(suffix)
                         : what == Ignored::Folder ? u'/' + literal(folder) + u'/'
                                                   : u'/' + literal(path);
    QFile file(root() + QStringLiteral("/.gitignore"));
    QByteArray text;
    if (file.exists()) {
        if (!file.open(QIODevice::ReadOnly)) {
            throw Failure(tr("The file could not be read: %1").arg(file.errorString()));
        }
        text = file.readAll();
        file.close();
    }
    const QByteArray end = text.contains("\r\n") ? "\r\n" : "\n";
    if (!text.isEmpty() && !text.endsWith('\n')) {
        text += end;
    }
    text += line.toUtf8() + end;
    QSaveFile out(file.fileName());
    if (!out.open(QIODevice::WriteOnly) || out.write(text) != text.size() || !out.commit()) {
        throw Failure(tr("The file could not be written: %1").arg(out.errorString()));
    }
    // (added for a commit elsewhere: it would stay in the list)
    const QByteArray name = path.toUtf8();
    const auto head = headOf(repo);
    const auto tree = treeOf(head.get());
    const auto committed = tree ? maybe<EntryPtr>([&](auto** e) { return git_tree_entry_bypath(e, tree.get(), name.constData()); }) : nullptr;
    const auto index = made<IndexPtr>([&](auto** i) { return git_repository_index(i, repo); });
    check(git_index_read(index.get(), 0));
    if (!committed && git_index_get_bypath(index.get(), name.constData(), 0)) {
        check(git_index_remove_bypath(index.get(), name.constData()));
        check(git_index_write(index.get()));
    }
    int ignored = 0;
    check(git_ignore_path_is_ignored(&ignored, repo, name.constData()));
    if (!ignored) {
        throw Failure(tr("Another .gitignore, in a folder below, still wants %1.").arg(path));
    }
}

void Repo::checkOut(const git_tree* tree) {
    QStringList files;
    git_checkout_options options = GIT_CHECKOUT_OPTIONS_INIT;
    options.checkout_strategy = GIT_CHECKOUT_SAFE;
    collectInTheWay(files, options);
    const int code = git_checkout_tree(repo, reinterpret_cast<const git_object*>(tree), &options);
    if (code == GIT_ECONFLICT || (code < 0 && !files.isEmpty())) {
        throw Failure(Failure::Kind::InTheWay, tr("These files have changes that are not committed and would be overwritten. Commit or discard them first: %1")
                                                       .arg(files.join(QStringLiteral(", "))));
    }
    check(code);
}

int Repo::fetchBigFiles(const git_tree* from, const git_tree* to) const {
    std::vector<lfs::Pointer> files;
    addPointers(repo, from, to, files);
    std::erase_if(files, [&](const lfs::Pointer& p) { return lfs::has(repo, p); });
    if (files.empty()) {
        return 0;
    }
    Network* n = Network::current();
    return n ? lfs::download(repo, *n, lfs::serverOf(repo, remoteUrl()), files) : static_cast<int>(files.size());
}

void Repo::revert(const QString& commit, const Person& person) {
    mustBeIdle();
    const auto who = signatureOf(person);
    const auto c = commitAt(repo, commit), head = commitAt(repo, QStringLiteral("HEAD"));
    if (git_commit_parentcount(c.get()) == 0) {
        throw Failure(tr("The first commit cannot be reverted."));
    }
    const auto index = made<IndexPtr>([&](auto** out) { return git_revert_commit(out, repo, c.get(), head.get(), git_commit_parentcount(c.get()) > 1 ? 1 : 0, nullptr); });
    if (git_index_has_conflicts(index.get())) {
        throw Failure(tr("The same places were changed again later, so this commit cannot be reverted by itself. Single files can be restored from the history."));
    }
    git_oid treeId, id;
    check(git_index_write_tree_to(&treeId, index.get(), repo));
    if (git_oid_equal(&treeId, git_commit_tree_id(head.get()))) {
        throw Failure(tr("Its changes are not there any more: there is nothing to revert."));
    }
    const auto tree = made<TreePtr>([&](auto** out) { return git_tree_lookup(out, repo, &treeId); });
    fetchBigFiles(treeOf(head.get()).get(), tree.get());
    checkOut(tree.get());
    const QString message = QStringLiteral("Revert \"%1\"\n\nThis reverts commit %2.\n").arg(QString::fromUtf8(git_commit_summary(c.get())), hex(*git_commit_id(c.get())));
    const git_commit* parent = head.get();
    check(git_commit_create(&id, repo, "HEAD", who.get(), who.get(), nullptr, message.toUtf8().constData(), tree.get(), 1, &parent));
}

void Repo::undoLast() {
    mustBeIdle();
    if (!state().canUndo) {
        throw Failure(tr("The last commit cannot be undone: it is on the server already, or it is a merge or the first one. It can be reverted."));
    }
    const auto parent = made<CommitPtr>([&](auto** out) { return git_commit_parent(out, headOf(repo).get(), 0); });
    check(git_reset(repo, reinterpret_cast<const git_object*>(parent.get()), GIT_RESET_MIXED, nullptr));
}

// --- Branches -----------------------------------------------------------------------------------------------------------------

std::vector<Branch> Repo::branches() const {
    std::vector<Branch> here, there;
    const QString current = branchOf(repo);
    git_branch_iterator* it = nullptr;
    check(git_branch_iterator_new(&it, repo, GIT_BRANCH_ALL));
    const Ptr<git_branch_iterator, git_branch_iterator_free> owned(it);
    git_reference* ref = nullptr;
    git_branch_t type = GIT_BRANCH_LOCAL;
    const QByteArray prefix = remoteName(repo) + '/';
    while (git_branch_next(&ref, &type, it) == 0) {
        const RefPtr r(ref);
        const char* name = nullptr;
        check(git_branch_name(&name, ref));
        if (type == GIT_BRANCH_LOCAL) {
            here.push_back({QString::fromUtf8(name), QString::fromUtf8(name) == current, false});
        } else if (QByteArrayView(name).startsWith(prefix) && git_reference_type(ref) == GIT_REFERENCE_DIRECT) {
            there.push_back({QString::fromUtf8(name + prefix.size()), false, true});
        }
    }
    if (here.empty() && !current.isEmpty()) {
        here.push_back({current, true, false});
    }
    for (const Branch& b: there) {
        if (std::none_of(here.begin(), here.end(), [&](const Branch& o) { return o.name == b.name; })) {
            here.push_back(b);
        }
    }
    return here;
}

void Repo::switchTo(const QString& name) {
    mustBeIdle();
    auto ref = maybe<RefPtr>([&](auto** out) { return git_branch_lookup(out, repo, name.toUtf8().constData(), GIT_BRANCH_LOCAL); });
    const auto there = ref ? nullptr : made<RefPtr>([&](auto** out) {
        return git_branch_lookup(out, repo, (remoteName(repo) + '/' + name.toUtf8()).constData(), GIT_BRANCH_REMOTE);
    });
    const auto commit = commitOf(ref ? ref.get() : there.get());
    const auto tree = treeOf(commit.get());
    fetchBigFiles(treeOf(headOf(repo).get()).get(), tree.get());
    checkOut(tree.get());
    if (!ref) {
        ref = made<RefPtr>([&](auto** out) { return git_branch_create(out, repo, name.toUtf8().constData(), commit.get(), 0); });
        check(git_branch_set_upstream(ref.get(), (remoteName(repo) + '/' + name.toUtf8()).constData()));
    }
    check(git_repository_set_head(repo, git_reference_name(ref.get())));
}

void Repo::createBranch(const QString& name) {
    mustBeIdle();
    const auto head = headOf(repo);
    if (!head) {
        throw Failure(tr("Commit something first."));
    }
    int valid = 0;
    check(git_branch_name_is_valid(&valid, name.toUtf8().constData()));
    if (!valid) {
        throw Failure(tr("“%1” cannot be the name of a branch.").arg(name));
    }
    git_reference* ref = nullptr;
    const int code = git_branch_create(&ref, repo, name.toUtf8().constData(), head.get(), 0);
    if (code == GIT_EEXISTS) {
        throw Failure(tr("There is a branch with this name already."));
    }
    check(code);
    const RefPtr owned(ref);
    check(git_repository_set_head(repo, git_reference_name(ref)));
}

// --- The server ---------------------------------------------------------------------------------------------------------------

QUrl Repo::asHttps(const QString& address) {
    // git@host:owner/name.git
    static const QRegularExpression scp(QStringLiteral("^(?:[^@/\\s]+@)?([^:/\\s]{2,}):(?!//)/?(.+)$"));
    if (const auto m = scp.match(address); m.hasMatch()) {
        return QUrl(QStringLiteral("https://") + m.captured(1) + u'/' + m.captured(2));
    }
    QUrl url(address);
    if (url.scheme() == QLatin1String("ssh") || url.scheme() == QLatin1String("git+ssh") || url.scheme() == QLatin1String("ssh+git")) {
        url.setScheme(QStringLiteral("https"));
        url.setPort(-1);
        url.setUserInfo({});
    }
    return url;
}

QUrl Repo::remoteUrl() const {
    const auto remote = remoteOf(repo);
    return remote ? asHttps(QString::fromUtf8(git_remote_url(remote.get()))) : QUrl();
}

void Repo::setRemote(const QUrl& url) {
    const QByteArray name = remoteName(repo), address = url.toString(QUrl::RemoveUserInfo).toUtf8();
    if (url.isEmpty()) {
        if (!name.isEmpty()) {
            check(git_remote_delete(repo, name.constData()));
        }
    } else if (name.isEmpty()) {
        made<RemotePtr>([&](auto** out) { return git_remote_create(out, repo, "origin", address.constData()); });
    } else {
        check(git_remote_set_url(repo, name.constData(), address.constData()));
    }
}

QString Repo::fetch(Network& network) {
    const auto remote = remoteOf(repo);
    if (!remote) {
        throw Failure(tr("This repository has no server yet."));
    }
    check(git_remote_set_instance_url(remote.get(), remoteUrl().toString(QUrl::RemoveUserInfo).toUtf8().constData()));
    network.progress(tr("Connecting"), 0, 0);
    git_fetch_options options = GIT_FETCH_OPTIONS_INIT;
    connectTo(options.callbacks);
    options.prune = GIT_FETCH_PRUNE;
    // (the connection is kept, for the name of the server's main branch)
    check(git_remote_connect(remote.get(), GIT_DIRECTION_FETCH, &options.callbacks, nullptr, nullptr));
    git_buf main = GIT_BUF_INIT;
    QString theirMain;
    if (git_remote_default_branch(&main, remote.get()) == 0) {
        theirMain = QString::fromUtf8(main.ptr).mid(11);
        git_buf_dispose(&main);
    }
    check(git_remote_download(remote.get(), nullptr, &options));
    check(git_remote_update_tips(remote.get(), &options.callbacks, GIT_REMOTE_UPDATE_FETCHHEAD, GIT_REMOTE_DOWNLOAD_TAGS_AUTO, "fetch"));
    git_remote_disconnect(remote.get());
    return theirMain;
}

int Repo::lookForNews(Network& network) {
    fetch(network);
    const auto there = commitOf(upstreamOf(repo).get());
    return there ? countBeyond(repo, there.get(), headOf(repo).get()) : 0;
}

Exchange Repo::pull(Network& network, const Person& person) {
    mustBeIdle();
    if (branchOf(repo).isEmpty()) {
        throw Failure(tr("A single commit is checked out. Switch to a branch first."));
    }
    const QString theirMain = fetch(network);

    // The first exchange of a repository begun here: its only branch is the server's main one, whatever that is called
    const QString own = branchOf(repo);
    const auto all = branches();
    if (!upstreamOf(repo) && !theirMain.isEmpty() && theirMain != own && std::count_if(all.begin(), all.end(), [](const Branch& b) { return !b.onlyThere; }) == 1) {
        if (headOf(repo)) {
            const auto ref = made<RefPtr>([&](auto** out) { return git_branch_lookup(out, repo, own.toUtf8().constData(), GIT_BRANCH_LOCAL); });
            made<RefPtr>([&](auto** out) { return git_branch_move(out, ref.get(), theirMain.toUtf8().constData(), 0); });
        } else {
            check(git_repository_set_head(repo, ("refs/heads/" + theirMain).toUtf8().constData()));
        }
    }
    return merge(person);
}

namespace {
QString choicesFile(git_repository* repo) { return QString::fromUtf8(git_repository_path(repo)) + QLatin1String(CHOICES); }
QJsonObject readChoices(git_repository* repo) {
    QFile file(choicesFile(repo));
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}
}  // namespace

/// Here and there together, in memory only
std::unique_ptr<Repo::Merge> Repo::mergeWithServer() const {
    auto m = std::make_unique<Merge>();
    m->ours = headOf(repo);
    m->theirs = commitOf(upstreamOf(repo).get());
    if (!m->ours || !m->theirs) {
        return nullptr;
    }
    git_merge_options options = GIT_MERGE_OPTIONS_INIT;
    m->index = made<IndexPtr>([&](auto** out) { return git_merge_commits(out, repo, m->ours.get(), m->theirs.get(), &options); });
    if (!git_index_has_conflicts(m->index.get())) {
        return m;
    }
    const QJsonObject choices = readChoices(repo);
    git_index_conflict_iterator* it = nullptr;
    check(git_index_conflict_iterator_new(&it, m->index.get()));
    const Ptr<git_index_conflict_iterator, git_index_conflict_iterator_free> owned(it);
    Merge::Sides s;
    while (git_index_conflict_next(&s.before, &s.mine, &s.theirs, it) == 0) {
        const git_index_entry* any = s.mine ? s.mine : s.theirs ? s.theirs : s.before;
        const QString path = QString::fromUtf8(any->path);
        // (a choice is for these two versions)
        const QJsonObject choice = choices[path].toObject();
        const bool chosen = !choice.isEmpty() && choice["mine"].toString() == Merge::idOf(s.mine) && choice["theirs"].toString() == Merge::idOf(s.theirs);
        m->conflicts.push_back({path, isText(repo, s.mine) && isText(repo, s.theirs), !s.mine, !s.theirs, chosen});
    }
    return m;
}

Exchange Repo::merge(const Person& person) {
    Exchange done;
    const auto theirs = commitOf(upstreamOf(repo).get());
    const auto ours = headOf(repo);
    if (!theirs || (ours && git_oid_equal(git_commit_id(ours.get()), git_commit_id(theirs.get())))) {
        return done;
    }
    done.received = countBeyond(repo, theirs.get(), ours.get());
    if (done.received == 0) {
        return done;
    }
    const QByteArray ref = ("refs/heads/" + branchOf(repo)).toUtf8();
    if (!ours || countBeyond(repo, ours.get(), theirs.get()) == 0) {  // nothing of one's own: theirs as it is
        const auto tree = treeOf(theirs.get());
        done.missing = fetchBigFiles(treeOf(ours.get()).get(), tree.get());
        checkOut(tree.get());
        made<RefPtr>([&](auto** out) { return git_reference_create(out, repo, ref.constData(), git_commit_id(theirs.get()), 1, "pull: fast-forward"); });
        done.files = true;
        return done;
    }
    const auto m = mergeWithServer();
    done.conflicts = static_cast<int>(std::count_if(m->conflicts.begin(), m->conflicts.end(), [](const Conflict& c) { return !c.chosen; }));
    if (done.conflicts > 0) {
        done.received = 0;
        return done;
    }
    const auto who = signatureOf(person);
    const QJsonObject choices = readChoices(repo);
    for (const Conflict& c: m->conflicts) {
        const auto sides = m->sidesOf(c.path);
        const QString result = choices[c.path].toObject()["result"].toString();
        git_index_entry entry = *(sides.mine ? sides.mine : sides.theirs);
        const QByteArray path = c.path.toUtf8();
        entry.path = path.constData();
        entry.flags = 0;
        check(git_index_conflict_remove(m->index.get(), path.constData()));
        if (!result.isEmpty()) {
            entry.id = oidOf(result);
            check(git_index_add(m->index.get(), &entry));
        }
    }
    git_oid treeId, id;
    check(git_index_write_tree_to(&treeId, m->index.get(), repo));
    const auto tree = made<TreePtr>([&](auto** out) { return git_tree_lookup(out, repo, &treeId); });
    done.missing = fetchBigFiles(treeOf(m->ours.get()).get(), tree.get());
    checkOut(tree.get());
    const QByteArray message = "Merge branch '" + branchOf(repo).toUtf8() + "' of " + remoteUrl().toString(QUrl::RemoveUserInfo).toUtf8() + '\n';
    const git_commit* parents[] = {m->ours.get(), m->theirs.get()};
    check(git_commit_create(&id, repo, "HEAD", who.get(), who.get(), nullptr, message.constData(), tree.get(), 2, parents));
    forgetChoices();
    done.files = true;
    return done;
}

Exchange Repo::finishMerge(const Person& person) {
    mustBeIdle();
    return merge(person);
}

Exchange Repo::push(Network& network) {
    mustBeIdle();
    Exchange done;
    const auto remote = remoteOf(repo);
    if (!remote) {
        throw Failure(tr("This repository has no server yet."));
    }
    const auto head = headOf(repo);
    const QString branch = branchOf(repo);
    if (!head) {
        return done;
    }
    if (branch.isEmpty()) {
        throw Failure(tr("A single commit is checked out. Switch to a branch first."));
    }
    const auto there = commitOf(upstreamOf(repo).get());
    done.sent = countBeyond(repo, head.get(), there.get());
    if (there && done.sent == 0) {
        return done;
    }
    // The big files first: the server may look for them
    std::vector<lfs::Pointer> files;
    const auto walk = made<WalkPtr>([&](auto** out) { return git_revwalk_new(out, repo); });
    check(git_revwalk_push_head(walk.get()));
    check(git_revwalk_hide_glob(walk.get(), "refs/remotes/*"));
    git_oid id;
    while (git_revwalk_next(&id, walk.get()) == 0) {
        const auto c = made<CommitPtr>([&](auto** out) { return git_commit_lookup(out, repo, &id); });
        const auto parent = git_commit_parentcount(c.get()) ? made<CommitPtr>([&](auto** out) { return git_commit_parent(out, c.get(), 0); }) : nullptr;
        addPointers(repo, treeOf(parent.get()).get(), treeOf(c.get()).get(), files);
    }
    if (!files.empty()) {
        lfs::upload(repo, network, lfs::serverOf(repo, remoteUrl()), files);
    }

    network.progress(tr("Sending"), 0, 0);
    check(git_remote_set_instance_url(remote.get(), remoteUrl().toString(QUrl::RemoveUserInfo).toUtf8().constData()));
    // The name it has on the server, if it follows one of another name
    QByteArray target = ("refs/heads/" + branch).toUtf8();
    const QByteArray full = target;
    git_buf merge = GIT_BUF_INIT;
    if (git_branch_upstream_merge(&merge, repo, full.constData()) == 0) {
        target = merge.ptr;
        git_buf_dispose(&merge);
    }
    QByteArray spec = full + ':' + target;
    char* specs[] = {spec.data()};
    const git_strarray list = {specs, 1};
    git_push_options options = GIT_PUSH_OPTIONS_INIT;
    connectTo(options.callbacks);
    check(git_remote_push(remote.get(), &list, &options));
    const auto ref = made<RefPtr>([&](auto** out) { return git_branch_lookup(out, repo, branch.toUtf8().constData(), GIT_BRANCH_LOCAL); });
    git_buf upstream = GIT_BUF_INIT;
    if (git_branch_upstream_name(&upstream, repo, full.constData()) == GIT_ENOTFOUND) {
        check(git_branch_set_upstream(ref.get(), (remoteName(repo) + '/' + branch.toUtf8()).constData()));
    }
    git_buf_dispose(&upstream);
    return done;
}

// --- Conflicts ----------------------------------------------------------------------------------------------------------------

std::vector<Piece> Repo::piecesOf(const QString& path) const {
    const auto m = mergeWithServer();
    if (!m) {
        return {};
    }
    const auto sides = m->sidesOf(path);
    git_merge_file_options options = GIT_MERGE_FILE_OPTIONS_INIT;
    options.our_label = "mine";
    options.their_label = "theirs";
    options.marker_size = MARKER;
    git_merge_file_result result = {};
    check(git_merge_file_from_index(&result, repo, sides.before, sides.mine, sides.theirs, &options));
    const QString text = QString::fromUtf8(result.ptr, static_cast<qsizetype>(result.len));
    git_merge_file_result_free(&result);

    const QString begins = QString(MARKER, u'<') + QStringLiteral(" mine"), middle(MARKER, u'='), ends = QString(MARKER, u'>') + QStringLiteral(" theirs");
    std::vector<Piece> pieces(1);
    enum { Same, Mine, Theirs } in = Same;
    for (qsizetype at = 0; at < text.size();) {
        const qsizetype end = text.indexOf(u'\n', at);
        const QString line = text.mid(at, end < 0 ? -1 : end + 1 - at);
        at += line.size();
        const QStringView bare = QStringView(line).trimmed();
        if (bare == begins) {
            pieces.push_back({true, {}, {}, {}});
            in = Mine;
        } else if (in == Mine && bare == middle) {
            in = Theirs;
        } else if (in == Theirs && bare == ends) {
            pieces.emplace_back();
            in = Same;
        } else {
            (in == Same ? pieces.back().same : in == Mine ? pieces.back().mine : pieces.back().theirs) += line;
        }
    }
    std::erase_if(pieces, [](const Piece& p) { return !p.conflict && p.same.isEmpty(); });
    return pieces;
}

std::optional<QByteArray> Repo::sideOf(const QString& path, bool theirs) const {
    const auto m = mergeWithServer();
    if (!m) {
        return std::nullopt;
    }
    const auto sides = m->sidesOf(path);
    const git_index_entry* e = theirs ? sides.theirs : sides.mine;
    return e ? std::optional(contentOf(e->id, path)) : std::nullopt;
}

bool Repo::saveSide(const QString& path, bool theirs, const QString& file) const {
    const auto m = mergeWithServer();
    const auto sides = m ? m->sidesOf(path) : Merge::Sides{};
    const git_index_entry* e = theirs ? sides.theirs : sides.mine;
    if (e) {
        save(e->id, path, file);
    }
    return e != nullptr;
}

namespace {
void writeChoice(git_repository* repo, const QString& path, const QString& mine, const QString& theirs, const QString& result) {
    QJsonObject all = readChoices(repo);
    all[path] = QJsonObject{{"mine", mine}, {"theirs", theirs}, {"result", result}};
    QSaveFile file(choicesFile(repo));
    if (!file.open(QIODevice::WriteOnly) || file.write(QJsonDocument(all).toJson()) < 0 || !file.commit()) {
        throw Failure(tr("The file could not be written: %1").arg(file.errorString()));
    }
}
}  // namespace

void Repo::choose(const QString& path, bool theirs) {
    if (const auto m = mergeWithServer()) {
        const auto sides = m->sidesOf(path);
        const QString mine = Merge::idOf(sides.mine), their = Merge::idOf(sides.theirs);
        writeChoice(repo, path, mine, their, theirs ? their : mine);
    }
}

void Repo::choose(const QString& path, const QByteArray& text) {
    if (const auto m = mergeWithServer()) {
        const auto sides = m->sidesOf(path);
        git_oid id;
        check(git_blob_create_from_buffer(&id, repo, text.constData(), static_cast<size_t>(text.size())));
        writeChoice(repo, path, Merge::idOf(sides.mine), Merge::idOf(sides.theirs), hex(id));
    }
}

void Repo::forgetChoices() { QFile::remove(choicesFile(repo)); }

// --- Git LFS ------------------------------------------------------------------------------------------------------------------

void Repo::useLfs() {
    QFile file(root() + QStringLiteral("/.gitattributes"));
    QByteArray text;
    if (file.open(QIODevice::ReadOnly)) {
        text = file.readAll();
        file.close();
    }
    if (!text.isEmpty() && !text.endsWith('\n')) {
        text += '\n';
    }
    for (const char* kind: {"pdf", "png", "jpg", "jpeg", "webp", "heic"}) {
        const QByteArray begins = QByteArray("*.") + kind + ' ';
        if (!text.startsWith(begins) && !text.contains('\n' + begins)) {
            text += begins + "filter=lfs diff=lfs merge=lfs -text\n";
        }
    }
    QSaveFile out(file.fileName());
    if (!out.open(QIODevice::WriteOnly) || out.write(text) != text.size() || !out.commit()) {
        throw Failure(tr("The file could not be written: %1").arg(out.errorString()));
    }
}

}  // namespace xqt::git
