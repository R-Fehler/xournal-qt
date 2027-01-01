/*
 * xournal-qt: the network of git (qt/docs/features/git.md): HTTP requests through Qt Network that wait for their answer
 * (on a worker thread, never on the UI's), and libgit2's transport made of them, so https works on every platform with
 * the system's certificates and proxy.
 *
 * The login goes to the repository's own server only, and only encrypted (or to this computer).
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QByteArray>
#include <QList>
#include <QPair>
#include <QString>
#include <QUrl>
#include <atomic>
#include <functional>
#include <memory>
#include <stdexcept>

class QIODevice;
class QNetworkAccessManager;
class QNetworkReply;

namespace xqt::git {

/// Why something in git did not work, with the sentence to show
class Failure: public std::runtime_error {
public:
    enum class Kind {
        Other,
        Login,      ///< the server wants a login, or refused it
        Network,    ///< no connection
        Cancelled,
        Person,     ///< no name and email for a commit
        InTheWay,   ///< files with changes that are not committed would be overwritten
        Behind,     ///< the server has commits that are not here
    };
    Failure(Kind kind, const QString& text): std::runtime_error(text.toStdString()), kind(kind) {}
    explicit Failure(const QString& text): Failure(Kind::Other, text) {}
    QString text() const { return QString::fromUtf8(what()); }
    const Kind kind;
};

struct Login {
    QString user, password;  ///< (or a token)
    bool empty() const { return user.isEmpty() && password.isEmpty(); }
};

/// "scheme://host:port": what a login is for
QString serverOf(const QUrl& url);

/// The network of one operation, on its thread while it lives
class Network {
public:
    /// What is done now ("Receiving"), how much of how much (0: not known). Called on the worker.
    using Progress = std::function<void(const QString& step, qint64 done, qint64 total)>;

    Network(QUrl repository, Login login, std::atomic_bool& cancelled, Progress progress);
    ~Network();
    Network(const Network&) = delete;
    Network& operator=(const Network&) = delete;
    /// That of this thread (nullptr: none)
    static Network* current();

    using Headers = QList<QPair<QByteArray, QByteArray>>;
    struct Answer {
        int status = 0;
        QByteArray body;
    };
    /// Asks and waits. `to`: the answer goes there and not into `body`. `withLogin`: only where it may go. Throws a Failure
    /// when there is no answer; a status that is not 2xx is returned (401: thrown).
    Answer ask(const QByteArray& verb, const QUrl& url, const Headers& headers, QIODevice* body, QIODevice* to, bool withLogin);

    /// Starts a request whose answer is read piece by piece (waitFor)
    std::unique_ptr<QNetworkReply> start(const QByteArray& verb, const QUrl& url, const Headers& headers, QIODevice* body, bool withLogin);
    /// Until something is there to read; false: it is at its end. Throws a Failure.
    bool waitFor(QNetworkReply& reply);

    bool isOwnServer(const QUrl& url) const { return serverOf(url) == serverOf(repository); }
    bool cancelled() const { return stop; }
    void progress(const QString& step, qint64 done, qint64 total) const;

    /// What went wrong in libgit2's transport, for the operation to throw
    std::unique_ptr<Failure> trouble;

private:
    const QUrl repository;
    const Login login;
    std::atomic_bool& stop;
    const Progress tell;
    std::unique_ptr<QNetworkAccessManager> manager;
    Network* const before;
};

/// libgit2 does http and https with it from now on
void registerTransport();

}  // namespace xqt::git
