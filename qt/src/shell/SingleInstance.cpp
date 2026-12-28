#include "SingleInstance.h"

#include <QDataStream>
#include <QLocalServer>
#include <QLocalSocket>

#ifdef Q_OS_WIN
#include <QCryptographicHash>
#else
#include <unistd.h>
#endif

namespace xqt {

SingleInstance::SingleInstance(QString key, QObject* parent): QObject(parent), key(std::move(key)) {
    if (this->key.isEmpty()) {
        this->key = QString("xournal-qt-%1").arg(userId());
    }
}

QString SingleInstance::userId() {
#ifdef Q_OS_WIN
    // A hash: user names may hold characters that do not belong in a pipe name.
    const QString user = qEnvironmentVariable("USERDOMAIN") + '\\' + qEnvironmentVariable("USERNAME");
    return QString::fromLatin1(QCryptographicHash::hash(user.toUtf8(), QCryptographicHash::Sha1).toHex().left(16));
#else
    return QString::number(getuid());
#endif
}

SingleInstance::~SingleInstance() = default;

bool SingleInstance::sendToRunningInstance(const QStringList& paths, int timeoutMs) {
    QLocalSocket socket;
    socket.connectToServer(key);
    if (!socket.waitForConnected(timeoutMs)) {
        return false;
    }
    QByteArray payload;
    QDataStream out(&payload, QIODevice::WriteOnly);
    out << paths;
    socket.write(payload);
    socket.flush();
    socket.waitForBytesWritten(timeoutMs);
    // Wait for the acknowledgement so that the files are not lost if the other instance is just quitting.
    const bool ok = socket.waitForReadyRead(timeoutMs) && socket.readAll().startsWith("ok");
    socket.disconnectFromServer();
    return ok;
}

bool SingleInstance::listen() {
    server = new QLocalServer(this);
    server->setSocketOptions(QLocalServer::UserAccessOption);
    if (!server->listen(key)) {
        // A stale socket from a crashed instance: nobody answered sendToRunningInstance(), so take it over.
        QLocalServer::removeServer(key);
        if (!server->listen(key)) {
            return false;
        }
    }
    connect(server, &QLocalServer::newConnection, this, [this] {
        while (QLocalSocket* socket = server->nextPendingConnection()) {
            connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
            connect(socket, &QLocalSocket::readyRead, this, [this, socket] {
                QDataStream in(socket);
                in.startTransaction();
                QStringList paths;
                in >> paths;
                if (!in.commitTransaction()) {
                    return;  // wait for the rest of the message
                }
                socket->write("ok");
                socket->flush();
                const auto isAction = [](const QString& p) { return p.startsWith(QLatin1String(ACTION)); };
                QStringList actions;
                std::copy_if(paths.begin(), paths.end(), std::back_inserter(actions), isAction);
                paths.removeIf(isAction);
                Q_EMIT filesRequested(paths);
                for (const QString& action: actions) {
                    Q_EMIT actionRequested(action.sliced(QLatin1String(ACTION).size()));
                }
            });
        }
    });
    return true;
}

}  // namespace xqt
