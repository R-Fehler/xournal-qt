#include "LoginStore.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>

#ifdef XQT_HAVE_KEYCHAIN
#include <keychain.h>
#endif

namespace xqt {

namespace {
LoginStore* current = nullptr;

#ifdef XQT_HAVE_KEYCHAIN
const QString SERVICE = QStringLiteral("xournal-qt");
/// What it is called in the keychain's own window
QString keyOf(const QString& server) { return QStringLiteral("git ") + server; }

/// (one entry with both, so that no name is left without its password)
QByteArray written(const git::Login& login) {
    return QJsonDocument(QJsonObject{{"user", login.user}, {"password", login.password}}).toJson(QJsonDocument::Compact);
}
std::optional<git::Login> readFrom(const QByteArray& bytes) {
    const QJsonObject o = QJsonDocument::fromJson(bytes).object();
    const git::Login login{o.value("user").toString(), o.value("password").toString()};
    return login.password.isEmpty() ? std::nullopt : std::optional(login);
}
QString problemOf(const QKeychain::Job& job) {
    if (job.error() == QKeychain::NoError || job.error() == QKeychain::EntryNotFound) {
        return {};
    }
    return job.errorString().isEmpty() ? QCoreApplication::translate("LoginStore", "it does not answer") : job.errorString();
}

class SystemKeychain final: public LoginStore {
public:
    bool available() const override { return QKeychain::isAvailable(); }
    void read(const QString& server, std::function<void(std::optional<git::Login>)> then) override {
        auto* job = new QKeychain::ReadPasswordJob(SERVICE);  // (each deletes itself)
        begin(job, server, [then = std::move(then)](QKeychain::Job* j) {
            auto* read = static_cast<QKeychain::ReadPasswordJob*>(j);
            then(read->error() == QKeychain::NoError ? readFrom(read->binaryData()) : std::nullopt);
        });
    }
    void write(const QString& server, const git::Login& login, std::function<void(QString)> then) override {
        auto* job = new QKeychain::WritePasswordJob(SERVICE);
        job->setBinaryData(written(login));
        begin(job, server, [then = std::move(then)](QKeychain::Job* j) { then(problemOf(*j)); });
    }
    void remove(const QString& server, std::function<void(QString)> then) override {
        begin(new QKeychain::DeletePasswordJob(SERVICE), server, [then = std::move(then)](QKeychain::Job* j) { then(problemOf(*j)); });
    }

private:
    static void begin(QKeychain::Job* job, const QString& server, std::function<void(QKeychain::Job*)> then) {
        job->setInsecureFallback(false);
        job->setKey(keyOf(server));
        QObject::connect(job, &QKeychain::Job::finished, qApp, std::move(then));
        job->start();
    }
};
#endif
}  // namespace

LoginStore* LoginStore::instance() { return current; }
void LoginStore::setInstance(LoginStore* store) { current = store; }

std::unique_ptr<LoginStore> LoginStore::ofTheSystem() {
#ifdef XQT_HAVE_KEYCHAIN
    return std::make_unique<SystemKeychain>();
#else
    return nullptr;
#endif
}

}  // namespace xqt
