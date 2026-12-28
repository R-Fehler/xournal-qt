#include "TypstPackages.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QRegularExpression>
#include <QStandardPaths>
#include <algorithm>
#include <mutex>
#include <optional>

#include "TypstFunctions.h"
#include "TypstLibrary.h"

namespace xqt::typst {

namespace {
QString tr(const char* text) { return QCoreApplication::translate("TypstPackages", text); }

std::mutex installerMutex;
PackageInstaller& installer() {
    static PackageInstaller f;
    return f;
}

struct Spec {
    QString space, name, version;
};
std::optional<Spec> parse(const QString& spec) {
    static const QRegularExpression form(
            QStringLiteral("^@([a-z0-9][a-z0-9-]*)/([a-z0-9][a-z0-9_-]*):(\\d+\\.\\d+\\.\\d+)$"));
    const auto m = form.match(spec);
    if (!m.hasMatch()) {
        return std::nullopt;
    }
    return Spec{m.captured(1), m.captured(2), m.captured(3)};
}
/// The file beside a package's versions that names where it came from.
QString sourceFile(const Spec& s) {
    return QDir(localPackageFolder()).filePath(QStringLiteral("%1/%2/.xqt-repository").arg(s.space, s.name));
}
}  // namespace

QList<QUrl> repositoryArchives(const QString& repository, const QString& spec) {
    const auto s = parse(spec);
    if (!s || s->space == QLatin1String("preview")) {
        return {};
    }
    QString text = repository.trimmed();
    if (!text.contains(QStringLiteral("://"))) {
        text.prepend(QStringLiteral("https://"));
    }
    QUrl url(text, QUrl::StrictMode);
    // (only a plain https address of a repository: no login in it, no query, no port games)
    if (!url.isValid() || url.scheme() != QLatin1String("https") || url.host().isEmpty() || !url.userInfo().isEmpty() ||
        url.hasQuery() || url.hasFragment() || url.port() != -1) {
        return {};
    }
    QStringList parts = url.path().split(u'/', Qt::SkipEmptyParts);
    if (!parts.isEmpty() && parts.last().endsWith(QLatin1String(".git"))) {
        parts.last().chop(4);
    }
    static const QRegularExpression part(QStringLiteral("^[A-Za-z0-9._-]+$"));
    if (parts.size() < 2 || std::any_of(parts.begin(), parts.end(), [](const QString& p) {
            return !part.match(p).hasMatch() || p == QLatin1String("..") || p == QLatin1String(".");
        })) {
        return {};
    }
    const QString base = QStringLiteral("https://%1/%2").arg(url.host(), parts.join(u'/'));
    const QString host = url.host().toLower();
    QList<QUrl> out;
    for (const QString& tag: {QStringLiteral("v") + s->version, s->version}) {
        if (host == QLatin1String("github.com")) {
            out << QUrl(QStringLiteral("%1/archive/refs/tags/%2.tar.gz").arg(base, tag));
        } else if (host.contains(QLatin1String("gitlab"))) {
            out << QUrl(QStringLiteral("%1/-/archive/%2/%3-%2.tar.gz").arg(base, tag, parts.last()));
        } else {
            out << QUrl(QStringLiteral("%1/archive/%2.tar.gz").arg(base, tag));
        }
    }
    return out;
}

QString rememberedRepository(const QString& spec) {
    const auto s = parse(spec);
    if (!s) {
        return {};
    }
    QFile f(sourceFile(*s));
    if (!f.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QString::fromUtf8(f.read(4096)).trimmed();
}

void rememberRepository(const QString& spec, const QString& repository) {
    const auto s = parse(spec);
    if (!s) {
        return;
    }
    const QString path = sourceFile(*s);
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile f(path);
    if (f.open(QIODevice::WriteOnly)) {
        f.write(repository.trimmed().toUtf8() + '\n');
        f.commit();
    }
}

QUrl packageUrl(const QString& spec) {
    // (as the compiler names them: only plain names and versions, so the address cannot point elsewhere)
    static const QRegularExpression form(QStringLiteral("^@preview/([a-z0-9][a-z0-9-]*):(\\d+\\.\\d+\\.\\d+)$"));
    const auto m = form.match(spec);
    if (!m.hasMatch()) {
        return {};
    }
    return QUrl(QStringLiteral("https://packages.typst.org/preview/%1-%2.tar.gz").arg(m.captured(1), m.captured(2)));
}

bool installPackage(const QString& spec, const QByteArray& archive, bool fromRepository, QString* error) {
    {
        std::lock_guard lock(installerMutex);
        if (installer()) {
            return installer()(spec, archive, fromRepository, error);
        }
    }
    QString why;
    const Functions* f = library(&why);
    if (!f) {
        if (error) {
            *error = why;
        }
        return false;
    }
    const QByteArray s = spec.toUtf8();
    char* message = nullptr;
    const bool ok = f->installPackage(s.constData(), static_cast<size_t>(s.size()),
                                      reinterpret_cast<const uint8_t*>(archive.constData()),
                                      static_cast<size_t>(archive.size()), fromRepository ? 1 : 0, &message) != 0;
    if (!ok && error) {
        *error = message ? QString::fromUtf8(message) : tr("The package could not be unpacked.");
    }
    if (message) {
        f->stringFree(message);
    }
    return ok;
}

void setPackageInstaller(PackageInstaller f) {
    std::lock_guard lock(installerMutex);
    installer() = std::move(f);
}

QString localPackageFolder() {
    const QString env = qEnvironmentVariable("TYPST_PACKAGE_PATH");
    if (!env.isEmpty()) {
        return env;
    }
    return QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)).filePath(QStringLiteral("typst/packages"));
}

QString downloadedPackageFolder() {
    const Functions* f = library();
    char* out = nullptr;
    if (!f || !f->packageCache(&out) || !out) {
        return {};
    }
    const QString path = QString::fromUtf8(out);
    f->stringFree(out);
    return path;
}

}  // namespace xqt::typst
