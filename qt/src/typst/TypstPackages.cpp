#include "TypstPackages.h"

#include <QCoreApplication>
#include <QDir>
#include <QRegularExpression>
#include <QStandardPaths>
#include <mutex>

#include "TypstFunctions.h"
#include "TypstLibrary.h"

namespace xqt::typst {

namespace {
QString tr(const char* text) { return QCoreApplication::translate("TypstPackages", text); }

std::mutex installerMutex;
std::function<bool(const QString&, const QByteArray&, QString*)>& installer() {
    static std::function<bool(const QString&, const QByteArray&, QString*)> f;
    return f;
}
}  // namespace

QUrl packageUrl(const QString& spec) {
    // (as the compiler names them: only plain names and versions, so the address cannot point elsewhere)
    static const QRegularExpression form(QStringLiteral("^@preview/([a-z0-9][a-z0-9-]*):(\\d+\\.\\d+\\.\\d+)$"));
    const auto m = form.match(spec);
    if (!m.hasMatch()) {
        return {};
    }
    return QUrl(QStringLiteral("https://packages.typst.org/preview/%1-%2.tar.gz").arg(m.captured(1), m.captured(2)));
}

bool installPackage(const QString& spec, const QByteArray& archive, QString* error) {
    {
        std::lock_guard lock(installerMutex);
        if (installer()) {
            return installer()(spec, archive, error);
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
                                      static_cast<size_t>(archive.size()), &message) != 0;
    if (!ok && error) {
        *error = message ? QString::fromUtf8(message) : tr("The package could not be unpacked.");
    }
    if (message) {
        f->stringFree(message);
    }
    return ok;
}

void setPackageInstaller(std::function<bool(const QString&, const QByteArray&, QString*)> f) {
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
