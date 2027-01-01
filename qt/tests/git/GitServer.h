/*
 * xournal-qt: a git server on this computer for the tests (server.py), and the program git beside the app's own git: what
 * one writes the other must read. Both are needed by the tests only; without them those tests are skipped.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <gtest/gtest.h>

#include "git/GitRepo.h"

namespace xqt::test {

/// Files, and the program git
struct GitTools {
    static void write(const QString& file, const QByteArray& bytes) {
        QDir().mkpath(QFileInfo(file).path());
        QFile f(file);
        ASSERT_TRUE(f.open(QIODevice::WriteOnly)) << file.toStdString();
        f.write(bytes);
    }
    static QByteArray read(const QString& file) {
        QFile f(file);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("(none)");
    }
    /// The program git in a folder: what it prints
    static QByteArray git(const QString& folder, const QStringList& arguments) {
        QProcess p;
        p.setWorkingDirectory(folder);
        p.setProcessChannelMode(QProcess::MergedChannels);
        p.start(QStringLiteral("git"), QStringList{"-c", "user.name=Git", "-c", "user.email=git@example.org"} + arguments);
        p.waitForFinished();
        return p.readAll().trimmed();
    }
    static bool hasGit() { return !QStandardPaths::findExecutable(QStringLiteral("git")).isEmpty(); }
    static bool hasLfs() { return !QStandardPaths::findExecutable(QStringLiteral("git-lfs")).isEmpty(); }
};

/// server.py with an empty repository r.git, for me:secret
class GitServer {
public:
    static bool possible() { return GitTools::hasGit() && !QStandardPaths::findExecutable(QStringLiteral("python3")).isEmpty(); }
    ~GitServer() { stop(); }
    bool start(const QString& folder) {
        QDir().mkpath(folder);
        process.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        process.start(QStringLiteral("python3"), {XQT_GIT_SERVER, folder, "me:secret"});
        port = process.waitForReadyRead() ? process.readLine().trimmed().toInt() : 0;
        GitTools::git(folder, {"init", "--bare", "-b", "main", "r.git"});
        return port > 0;
    }
    void stop() {
        process.kill();
        process.waitForFinished();
    }
    QUrl url(const QString& path = "r.git") const { return QUrl(QStringLiteral("http://127.0.0.1:%1/%2").arg(port).arg(path)); }
    int port = 0;

private:
    QProcess process;
};

/// A place for repositories
class GitPlace: public ::testing::Test, public GitTools {
protected:
    void SetUp() override {
        ASSERT_TRUE(tmp.isValid());
        root = QDir(tmp.path()).canonicalPath();
    }
    QString at(const QString& name) const { return root + u'/' + name; }
    /// The files that are not committed: "M a.txt", "+ b.txt", "- c.txt"
    static QStringList changed(const git::Repo& repo) {
        QStringList list;
        for (const auto& f: repo.state().files) {
            list << QStringLiteral("%1 %2").arg(f.kind == git::FileChange::Kind::New ? '+' : f.kind == git::FileChange::Kind::Deleted ? '-' : 'M').arg(f.path);
        }
        return list;
    }
    /// What a Failure says; "" when nothing failed
    template <typename F>
    static QString failure(F&& f) {
        try {
            f();
        } catch (const git::Failure& e) {
            return e.text();
        }
        return {};
    }
    const git::Person ann{"Ann", "ann@example.org"}, bob{"Bob", "bob@example.org"};
    QTemporaryDir tmp;
    QString root;
};

/// … with a server
class GitServerPlace: public GitPlace {
protected:
    void SetUp() override {
        ASSERT_NO_FATAL_FAILURE(GitPlace::SetUp());
        if (!GitServer::possible()) {
            GTEST_SKIP() << "needs the programs git and python3";
        }
        ASSERT_TRUE(server.start(at("server")));
    }
    QUrl url(const QString& path = "r.git") const { return server.url(path); }
    /// The network of an exchange with it
    struct Net {
        explicit Net(const QUrl& url, git::Login login = {"me", "secret"}):
                network(url, std::move(login), stop, [this](const QString& step, qint64, qint64) { steps << step; }) {}
        std::atomic_bool stop = false;
        QStringList steps;
        git::Network network;
    };
    /// Everything that changed committed, then pulled and pushed
    git::Exchange sync(const QString& folder, const git::Person& who) {
        git::Repo repo(at(folder));
        QStringList paths;
        for (const auto& f: repo.state().files) {
            paths << f.path;
        }
        if (!paths.isEmpty()) {
            repo.commit(paths, "Notes", who);
        }
        Net net(repo.remoteUrl());
        git::Exchange e = repo.pull(net.network, who);
        if (e.conflicts == 0) {
            e.sent = repo.push(net.network).sent;
        }
        return e;
    }
    void clone(const QString& folder) {
        Net net(url());
        git::Repo::clone(url(), at(folder), net.network);
    }
    GitServer server;
};

}  // namespace xqt::test
