#include "GitLfs.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUuid>
#include <algorithm>
#include <git2.h>
#include <git2/sys/errors.h>
#include <git2/sys/filter.h>
#include <memory>

#include "GitHttp.h"

namespace xqt::git::lfs {

namespace {
constexpr QByteArrayView VERSION("version https://git-lfs.github.com/spec/v1\n");
constexpr const char* JSON = "application/vnd.git-lfs+json";
constexpr size_t AT_ONCE = 100;       ///< files in one question
constexpr qsizetype PIECE = 256 * 1024;  ///< of a file that is read (bytes)

QString tr(const char* text) { return QCoreApplication::translate("Git", text); }

/// Hands on what it gets, and the hash of it
class Hashing final: public QIODevice {
public:
    explicit Hashing(QIODevice& to): to(to) { open(WriteOnly); }
    QByteArray hash() const { return sum.result().toHex(); }

protected:
    qint64 readData(char*, qint64) override { return -1; }
    qint64 writeData(const char* data, qint64 size) override {
        sum.addData(QByteArrayView(data, size));
        return to.write(data, size);
    }

private:
    QIODevice& to;
    QCryptographicHash sum{QCryptographicHash::Sha256};
};

/// A file on its way through the filter, piece by piece: the big ones are never in memory as a whole. Into git its pointer
/// comes out, and the file itself goes into .git/lfs; out of git the other way round. What is not meant for it (a file that
/// is a pointer already, a pointer whose file is not here) comes out as it went in.
struct Stream {
    git_writestream base;
    git_writestream* next;
    git_repository* repository;
    bool intoGit;
    bool keeps;  ///< (not when libgit2 only wants to know whether a file was changed)
    bool bad = false;
    QByteArray start = {};  ///< until it is too long for a pointer
    bool big = false;
    qint64 size = 0;
    QCryptographicHash sum{QCryptographicHash::Sha256};
    std::unique_ptr<QSaveFile> copy = nullptr;

    static Stream& of(git_writestream* s) { return *reinterpret_cast<Stream*>(s); }

    bool give(const char* data, qint64 bytes) { return next->write(next, data, static_cast<size_t>(bytes)) >= 0; }

    /// A piece of a file that is no pointer
    bool take(QByteArrayView piece) {
        if (!intoGit) {
            return give(piece.data(), piece.size());
        }
        if (keeps && !copy) {
            // (what it will be called is known at its end only)
            const QString folder = QString::fromUtf8(git_repository_commondir(repository)) + QStringLiteral("lfs/tmp");
            QDir().mkpath(folder);
            copy = std::make_unique<QSaveFile>(folder + u'/' + QUuid::createUuid().toString(QUuid::WithoutBraces));
            if (!copy->open(QIODevice::WriteOnly)) {
                return cannotWrite();
            }
        }
        sum.addData(piece);
        size += piece.size();
        return !copy || copy->write(piece.data(), piece.size()) == piece.size() || cannotWrite();
    }
    static bool cannotWrite() {
        git_error_set_str(GIT_ERROR_OS, "cannot write into .git/lfs");
        return false;
    }

    bool write(QByteArrayView piece) {
        if (!big && start.size() + piece.size() <= LONGEST) {
            start += piece;
            return true;
        }
        if (!big) {
            big = true;
            if (!start.isEmpty() && !take(start)) {
                return false;
            }
        }
        return take(piece);
    }

    bool end() {
        if (!big) {
            const auto pointer = read(start);
            if (!intoGit) {
                return pointer && has(repository, *pointer) ? giveFile(fileOf(repository, *pointer)) : give(start.constData(), start.size());
            }
            if (pointer || start.isEmpty()) {  // (an empty file is no pointer in git-lfs either)
                return give(start.constData(), start.size());
            }
            if (!take(start)) {
                return false;
            }
        }
        if (!intoGit) {
            return true;
        }
        const Pointer made{sum.result().toHex(), size};
        if (copy && !has(repository, made)) {
            const QString file = fileOf(repository, made), now = copy->fileName();
            QDir().mkpath(QFileInfo(file).path());
            QFile::remove(file);  // (one that was not written to its end)
            if (!copy->commit() || !QFile::rename(now, file)) {
                QFile::remove(now);
                return cannotWrite();
            }
        }
        const QByteArray text = lfs::write(made);
        return give(text.constData(), text.size());
    }

    bool giveFile(const QString& name) {
        QFile file(name);
        if (!file.open(QIODevice::ReadOnly)) {
            git_error_set_str(GIT_ERROR_OS, "cannot read from .git/lfs");
            return false;
        }
        QByteArray piece(PIECE, Qt::Uninitialized);
        qint64 n = 0;
        while ((n = file.read(piece.data(), piece.size())) > 0) {
            if (!give(piece.constData(), n)) {
                return false;
            }
        }
        return n == 0;
    }
};

int makeStream(git_writestream** out, git_filter*, void**, const git_filter_source* source, git_writestream* next) {
    const auto write = [](git_writestream* s, const char* data, size_t size) {
        Stream& stream = Stream::of(s);
        stream.bad = stream.bad || !stream.write(QByteArrayView(data, static_cast<qsizetype>(size)));
        return stream.bad ? -1 : 0;
    };
    const auto close = [](git_writestream* s) {
        Stream& stream = Stream::of(s);
        const bool good = !stream.bad && stream.end();
        // (the next one is closed in any case)
        const int closed = stream.next->close(stream.next);
        return good ? closed : -1;
    };
    const auto free = [](git_writestream* s) { delete &Stream::of(s); };
    auto* s = new Stream{.base = {write, close, free},
                         .next = next,
                         .repository = git_filter_source_repo(source),
                         .intoGit = git_filter_source_mode(source) == GIT_FILTER_CLEAN,
                         .keeps = !(git_filter_source_flags(source) & GIT_FILTER_ALLOW_UNSAFE)};
    *out = &s->base;
    return 0;
}

QJsonObject objectOf(const Pointer& p) { return {{"oid", QString::fromLatin1(p.oid)}, {"size", p.size}}; }

/// What the server says is to be done for each file
QJsonArray batch(Network& network, const QUrl& server, const char* operation, const std::vector<Pointer>& files) {
    QJsonArray objects;
    for (const Pointer& p: files) {
        objects.append(objectOf(p));
    }
    QByteArray question = QJsonDocument(QJsonObject{{"operation", operation},
                                                    {"transfers", QJsonArray{"basic"}},
                                                    {"objects", objects},
                                                    {"hash_algo", "sha256"}}).toJson(QJsonDocument::Compact);
    QBuffer body(&question);
    body.open(QIODevice::ReadOnly);
    QUrl url = server;
    url.setPath(server.path() + QStringLiteral("/objects/batch"));
    const auto answer = network.ask("POST", url, {{"Accept", JSON}, {"Content-Type", JSON}}, &body, nullptr, true);
    const QJsonObject json = QJsonDocument::fromJson(answer.body).object();
    if (answer.status == 403) {
        throw Failure(Failure::Kind::Login, tr("This login may not do that on %1 (403).").arg(url.host()));
    }
    if (answer.status == 404 || (answer.status == 200 && !json.contains("objects"))) {
        throw Failure(tr("This server has no store for big files (Git LFS)."));
    }
    if (answer.status != 200) {
        const QString says = json["message"].toString();
        throw Failure(tr("The store for big files (Git LFS) answered with an error (%1). %2").arg(answer.status).arg(says));
    }
    return json["objects"].toArray();
}

/// The address and headers of an action of an answer
struct Action {
    QUrl url;
    Network::Headers headers;
    bool hasLogin = false;
};
std::optional<Action> actionOf(const QJsonObject& object, const char* name) {
    const QJsonObject json = object["actions"].toObject()[QLatin1String(name)].toObject();
    Action a;
    a.url = QUrl(json["href"].toString());
    if (!a.url.isValid() || (a.url.scheme() != QLatin1String("https") && a.url.scheme() != QLatin1String("http"))) {
        return std::nullopt;
    }
    const QJsonObject headers = json["header"].toObject();
    for (auto it = headers.begin(); it != headers.end(); ++it) {
        a.headers.emplaceBack(it.key().toLatin1(), it.value().toString().toUtf8());
        a.hasLogin = a.hasLogin || it.key().compare(QLatin1String("authorization"), Qt::CaseInsensitive) == 0;
    }
    return a;
}

template <typename F>
void inParts(const std::vector<Pointer>& files, F&& f) {
    for (size_t i = 0; i < files.size(); i += AT_ONCE) {
        f(std::vector<Pointer>(files.begin() + static_cast<long>(i), files.begin() + static_cast<long>(std::min(files.size(), i + AT_ONCE))));
    }
}

qint64 sizeOf(const std::vector<Pointer>& files) {
    qint64 all = 0;
    for (const Pointer& p: files) {
        all += p.size;
    }
    return all;
}
}  // namespace

std::optional<Pointer> read(QByteArrayView text) {
    if (text.size() > LONGEST || !text.startsWith(VERSION)) {
        return std::nullopt;
    }
    static const QRegularExpression oid(QStringLiteral("^oid sha256:([0-9a-f]{64})$"), QRegularExpression::MultilineOption);
    static const QRegularExpression size(QStringLiteral("^size ([0-9]{1,18})$"), QRegularExpression::MultilineOption);
    const QString all = QString::fromLatin1(text);
    const auto o = oid.match(all), s = size.match(all);
    if (!o.hasMatch() || !s.hasMatch()) {
        return std::nullopt;
    }
    return Pointer{o.captured(1).toLatin1(), s.captured(1).toLongLong()};
}

QByteArray write(const Pointer& p) {
    return VERSION.toByteArray() + "oid sha256:" + p.oid + "\nsize " + QByteArray::number(p.size) + '\n';
}

QString fileOf(git_repository* repository, const Pointer& p) {
    const QString oid = QString::fromLatin1(p.oid);
    return QString::fromUtf8(git_repository_commondir(repository)) + QStringLiteral("lfs/objects/") + oid.left(2) + u'/' + oid.mid(2, 2) + u'/' + oid;
}

bool has(git_repository* repository, const Pointer& p) {
    const QFileInfo file(fileOf(repository, p));
    return file.exists() && file.size() == p.size;
}

void registerFilter() {
    static git_filter filter = [] {
        git_filter f = GIT_FILTER_INIT;
        f.attributes = "filter=lfs";
        f.stream = makeStream;
        return f;
    }();
    git_filter_register("lfs", &filter, GIT_FILTER_DRIVER_PRIORITY);
}

QUrl serverOf(git_repository* repository, const QUrl& remote) {
    // .lfsconfig comes with the repository: it may say where the files are, but the login is only for the repository's own
    // server (Network)
    for (const QString& file: {QString::fromUtf8(git_repository_path(repository)) + QStringLiteral("config"),
                               QString::fromUtf8(git_repository_workdir(repository)) + QStringLiteral(".lfsconfig")}) {
        git_config* config = nullptr;
        git_buf value = GIT_BUF_INIT;
        if (git_config_open_ondisk(&config, file.toUtf8().constData()) == 0 && git_config_get_string_buf(&value, config, "lfs.url") == 0) {
            const QUrl url(QString::fromUtf8(value.ptr));
            git_buf_dispose(&value);
            git_config_free(config);
            if (url.scheme() == QLatin1String("https") || url.scheme() == QLatin1String("http")) {
                return url.adjusted(QUrl::StripTrailingSlash | QUrl::RemoveUserInfo);
            }
            continue;
        }
        git_config_free(config);
    }
    QUrl url = remote.adjusted(QUrl::StripTrailingSlash | QUrl::RemoveUserInfo | QUrl::RemoveQuery);
    QString path = url.path();
    if (!path.endsWith(QLatin1String(".git"))) {
        path += QStringLiteral(".git");
    }
    url.setPath(path + QStringLiteral("/info/lfs"));
    return url;
}

int download(git_repository* repository, Network& network, const QUrl& server, const std::vector<Pointer>& files) {
    std::vector<Pointer> wanted;
    std::copy_if(files.begin(), files.end(), std::back_inserter(wanted), [&](const Pointer& p) { return !has(repository, p); });
    const qint64 all = sizeOf(wanted);
    qint64 done = 0;
    int missing = 0;
    inParts(wanted, [&](const std::vector<Pointer>& part) {
        const QJsonArray objects = batch(network, server, "download", part);
        for (const Pointer& p: part) {
            const auto it = std::find_if(objects.begin(), objects.end(), [&](const QJsonValue& v) { return v["oid"].toString().toLatin1() == p.oid; });
            const auto action = it == objects.end() ? std::nullopt : actionOf(it->toObject(), "download");
            if (!action) {
                ++missing;
                continue;
            }
            network.progress(tr("Receiving big files"), done, all);
            const QString file = fileOf(repository, p);
            QDir().mkpath(QFileInfo(file).path());
            QSaveFile out(file);
            if (!out.open(QIODevice::WriteOnly)) {
                throw Failure(tr("The file could not be written: %1").arg(out.errorString()));
            }
            Hashing checked(out);
            const auto answer = network.ask("GET", action->url, action->headers, nullptr, &checked, !action->hasLogin);
            if (answer.status == 404) {
                ++missing;
                continue;
            }
            if (answer.status != 200) {
                throw Failure(tr("A big file could not be received (%1).").arg(answer.status));
            }
            if (checked.hash() != p.oid) {
                throw Failure(tr("A big file arrived damaged."));
            }
            if (!out.commit()) {
                throw Failure(tr("The file could not be written: %1").arg(out.errorString()));
            }
            done += p.size;
        }
    });
    return missing;
}

void upload(git_repository* repository, Network& network, const QUrl& server, const std::vector<Pointer>& files) {
    std::vector<Pointer> ours;
    std::copy_if(files.begin(), files.end(), std::back_inserter(ours), [&](const Pointer& p) { return has(repository, p); });
    const qint64 all = sizeOf(ours);
    qint64 done = 0;
    inParts(ours, [&](const std::vector<Pointer>& part) {
        const QJsonArray objects = batch(network, server, "upload", part);
        for (const QJsonValue& v: objects) {
            const QJsonObject object = v.toObject();
            const Pointer p{object["oid"].toString().toLatin1(), object["size"].toInteger()};
            if (std::find(part.begin(), part.end(), p) == part.end()) {
                continue;  // (not asked for)
            }
            if (object.contains("error")) {
                throw Failure(tr("The server did not take a big file: %1").arg(object["error"]["message"].toString()));
            }
            if (const auto action = actionOf(object, "upload")) {  // (none: it has it)
                network.progress(tr("Sending big files"), done, all);
                QFile file(fileOf(repository, p));
                if (!file.open(QIODevice::ReadOnly)) {
                    throw Failure(tr("The file could not be read: %1").arg(file.errorString()));
                }
                auto headers = action->headers;
                if (std::none_of(headers.begin(), headers.end(), [](const auto& h) { return h.first.compare("content-type", Qt::CaseInsensitive) == 0; })) {
                    headers.emplaceBack("Content-Type", "application/octet-stream");
                }
                const auto answer = network.ask("PUT", action->url, headers, &file, nullptr, !action->hasLogin);
                if (answer.status / 100 != 2) {
                    throw Failure(tr("The server did not take a big file: %1").arg(answer.status));
                }
                if (const auto verify = actionOf(object, "verify")) {
                    QByteArray question = QJsonDocument(objectOf(p)).toJson(QJsonDocument::Compact);
                    QBuffer body(&question);
                    body.open(QIODevice::ReadOnly);
                    auto asks = verify->headers;
                    asks.emplaceBack("Accept", JSON);
                    asks.emplaceBack("Content-Type", JSON);
                    if (network.ask("POST", verify->url, asks, &body, nullptr, !verify->hasLogin).status / 100 != 2) {
                        throw Failure(tr("The server did not take a big file: %1").arg(p.oid));
                    }
                }
            }
            done += p.size;
        }
    });
}

}  // namespace xqt::git::lfs
