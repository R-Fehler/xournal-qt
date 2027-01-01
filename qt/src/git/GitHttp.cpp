#include "GitHttp.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <git2.h>
#include <git2/sys/errors.h>
#include <git2/sys/transport.h>

namespace xqt::git {

namespace {
constexpr int SILENCE = 30'000;             ///< without a byte for so long (ms): given up
constexpr int LOOK = 100;                   ///< how often "cancel" is looked at (ms)
constexpr qint64 READ_AHEAD = 4'000'000;    ///< of an answer, before it is taken (bytes)

QString tr(const char* text) { return QCoreApplication::translate("Git", text); }
thread_local Network* here = nullptr;

bool isThisComputer(const QUrl& url) {
    return url.host() == QLatin1String("localhost") || QHostAddress(url.host()).isLoopback();
}
}  // namespace

QString serverOf(const QUrl& url) {
    const QString scheme = url.scheme().toLower();
    return scheme + QStringLiteral("://") + url.host().toLower() + u':' +
           QString::number(url.port(scheme == QLatin1String("http") ? 80 : 443));
}

Network::Network(QUrl repository, Login login, std::atomic_bool& cancelled, Progress progress):
        repository(std::move(repository)),
        login(std::move(login)),
        stop(cancelled),
        tell(std::move(progress)),
        manager(std::make_unique<QNetworkAccessManager>()),
        before(here) {
    here = this;
}
Network::~Network() { here = before; }
Network* Network::current() { return here; }

void Network::progress(const QString& step, qint64 done, qint64 total) const {
    if (tell) {
        tell(step, done, total);
    }
}

std::unique_ptr<QNetworkReply> Network::start(const QByteArray& verb, const QUrl& url, const Headers& headers, QIODevice* body,
                                              bool withLogin) {
    QNetworkRequest request(url);
    bool secret = false;
    for (const auto& [name, value]: headers) {
        request.setRawHeader(name, value);
        secret = secret || name.compare("authorization", Qt::CaseInsensitive) == 0;
    }
    request.setRawHeader("User-Agent", "git/2.0 (xournal-qt)");  // (some servers answer only to "git/…")
    if (withLogin && !login.empty() && isOwnServer(url)) {
        if (url.scheme() != QLatin1String("https") && !isThisComputer(url)) {
            throw Failure(tr("The address begins with http://, so a login would be sent without encryption. Use https://."));
        }
        request.setRawHeader("Authorization", "Basic " + (login.user + u':' + login.password).toUtf8().toBase64());
        secret = true;
    }
    // (a secret is not taken along to another server)
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         secret ? QNetworkRequest::SameOriginRedirectPolicy : QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute, QNetworkRequest::Manual);
    std::unique_ptr<QNetworkReply> reply(manager->sendCustomRequest(request, verb, body));
    reply->setReadBufferSize(READ_AHEAD);
    return reply;
}

bool Network::waitFor(QNetworkReply& reply) {
    if (reply.bytesAvailable() > 0) {
        return true;
    }
    QEventLoop loop;
    QTimer look;
    QElapsedTimer silent;
    silent.start();
    QObject::connect(&reply, &QNetworkReply::readyRead, &loop, &QEventLoop::quit);
    QObject::connect(&reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QObject::connect(&reply, &QNetworkReply::uploadProgress, &loop, [&silent] { silent.restart(); });
    QObject::connect(&look, &QTimer::timeout, &loop, &QEventLoop::quit);
    look.start(LOOK);
    while (reply.bytesAvailable() == 0 && !reply.isFinished()) {
        loop.exec();
        if (stop) {
            reply.abort();
            throw Failure(Failure::Kind::Cancelled, tr("Stopped."));
        }
        if (silent.elapsed() > SILENCE) {
            reply.abort();
            throw Failure(Failure::Kind::Network, tr("%1 does not answer.").arg(reply.url().host()));
        }
    }
    const int status = reply.attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status == 401) {
        throw Failure(Failure::Kind::Login, login.empty() ? tr("%1 asks for a login.").arg(reply.url().host())
                                                          : tr("%1 refused this login.").arg(reply.url().host()));
    }
    if (reply.error() == QNetworkReply::InsecureRedirectError) {
        throw Failure(tr("%1 leads to another server; the login is not sent there. Use the address it is at now.").arg(reply.request().url().host()));
    }
    if (reply.isFinished() && status == 0) {
        throw Failure(Failure::Kind::Network, reply.error() == QNetworkReply::SslHandshakeFailedError
                                                      ? tr("The certificate of %1 is not trusted here: %2").arg(reply.url().host(), reply.errorString())
                                                      : tr("No connection to %1 (%2)").arg(reply.url().host(), reply.errorString()));
    }
    if (reply.isFinished() && status < 300 && reply.error() != QNetworkReply::NoError) {
        throw Failure(Failure::Kind::Network, tr("The connection to %1 broke off (%2)").arg(reply.url().host(), reply.errorString()));
    }
    return reply.bytesAvailable() > 0;
}

Network::Answer Network::ask(const QByteArray& verb, const QUrl& url, const Headers& headers, QIODevice* body, QIODevice* to, bool withLogin) {
    const auto reply = start(verb, url, headers, body, withLogin);
    Answer answer;
    while (waitFor(*reply)) {
        const QByteArray piece = reply->readAll();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (!to || status >= 300) {
            answer.body += piece;
        } else if (to->write(piece) != piece.size()) {
            throw Failure(tr("The file could not be written: %1").arg(to->errorString()));
        }
    }
    answer.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    return answer;
}

// --- libgit2's transport ------------------------------------------------------------------------------------------------------

namespace {
struct Subtransport {
    git_smart_subtransport base;
    /// Where the repository is, if its server said that it moved
    QString url;
};

/// One request with its answer: written to first, then read
struct Stream {
    git_smart_subtransport_stream base;
    Subtransport* owner = nullptr;
    QUrl url;
    bool posts = false;
    QByteArray wanted;  ///< the kind of answer
    QByteArray kind;    ///< the kind of question
    QByteArray question;
    std::unique_ptr<QBuffer> body;
    std::unique_ptr<QNetworkReply> reply;
};

/// A Failure on its way through libgit2, which is C
template <typename F>
int guarded(F&& f) {
    try {
        f();
        return 0;
    } catch (const Failure& e) {
        if (here && !here->trouble) {
            here->trouble = std::make_unique<Failure>(e);
        }
        git_error_set_str(GIT_ERROR_NET, e.what());
        return e.kind == Failure::Kind::Login ? GIT_EAUTH : GIT_EUSER;
    }
}

int streamRead(git_smart_subtransport_stream* stream, char* buffer, size_t size, size_t* read) {
    auto& s = *reinterpret_cast<Stream*>(stream);
    *read = 0;
    return guarded([&] {
        if (!here) {
            throw Failure(tr("No network here."));
        }
        if (!s.reply) {
            Network::Headers headers{{"Accept", s.wanted}};
            if (s.posts) {
                headers.emplaceBack("Content-Type", s.kind);
                s.body = std::make_unique<QBuffer>(&s.question);
                s.body->open(QIODevice::ReadOnly);
            }
            s.reply = here->start(s.posts ? "POST" : "GET", s.url, headers, s.body.get(), true);
            here->waitFor(*s.reply);
            const int status = s.reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (status == 403) {
                throw Failure(Failure::Kind::Login, tr("This login may not do that on %1 (403).").arg(s.url.host()));
            }
            if (status == 404) {
                throw Failure(Failure::Kind::Login, tr("There is no repository at this address, or this login may not see it."));
            }
            if (status != 200) {
                throw Failure(tr("%1 answered with an error (%2).").arg(s.url.host()).arg(status));
            }
            if (!s.reply->header(QNetworkRequest::ContentTypeHeader).toByteArray().startsWith(s.wanted)) {
                throw Failure(tr("There is no git repository at this address."));
            }
            if (!s.posts) {  // (renamed: the next ones go there at once)
                const QString now = s.reply->url().toString(QUrl::RemoveQuery);
                if (now.endsWith(QLatin1String("/info/refs"))) {
                    s.owner->url = now.chopped(10);
                }
            }
        }
        if (here->waitFor(*s.reply)) {
            *read = static_cast<size_t>(std::max<qint64>(0, s.reply->read(buffer, static_cast<qint64>(size))));
        }
    });
}
int streamWrite(git_smart_subtransport_stream* stream, const char* buffer, size_t size) {
    auto& s = *reinterpret_cast<Stream*>(stream);
    return guarded([&] {
        if (here && here->cancelled()) {
            throw Failure(Failure::Kind::Cancelled, tr("Stopped."));
        }
        s.question.append(buffer, static_cast<qsizetype>(size));
    });
}
void streamFree(git_smart_subtransport_stream* stream) { delete reinterpret_cast<Stream*>(stream); }

int action(git_smart_subtransport_stream** out, git_smart_subtransport* transport, const char* url, git_smart_service_t service) {
    auto& t = *reinterpret_cast<Subtransport*>(transport);
    const bool asks = service == GIT_SERVICE_UPLOADPACK_LS || service == GIT_SERVICE_RECEIVEPACK_LS;
    const QByteArray name = service == GIT_SERVICE_UPLOADPACK_LS || service == GIT_SERVICE_UPLOADPACK ? "git-upload-pack" : "git-receive-pack";
    QString at = asks || t.url.isEmpty() ? QString::fromUtf8(url) : t.url;
    while (at.endsWith(u'/')) {
        at.chop(1);
    }
    auto s = std::make_unique<Stream>();
    s->base = {transport, streamRead, streamWrite, streamFree};
    s->owner = &t;
    s->posts = !asks;
    s->url = QUrl(asks ? at + QStringLiteral("/info/refs?service=") + QLatin1String(name) : at + u'/' + QLatin1String(name));
    s->url.setUserInfo({});
    s->wanted = "application/x-" + name + (asks ? "-advertisement" : "-result");
    s->kind = "application/x-" + name + "-request";
    *out = &s.release()->base;
    return 0;
}
int closeTransport(git_smart_subtransport*) { return 0; }
void freeTransport(git_smart_subtransport* transport) { delete reinterpret_cast<Subtransport*>(transport); }
int makeTransport(git_smart_subtransport** out, git_transport*, void*) {
    auto* t = new Subtransport{{action, closeTransport, freeTransport}, {}};
    *out = &t->base;
    return 0;
}
}  // namespace

void registerTransport() {
    static git_smart_subtransport_definition definition = {makeTransport, 1, nullptr};
    git_transport_register("http", git_transport_smart, &definition);
    git_transport_register("https", git_transport_smart, &definition);
}

}  // namespace xqt::git
