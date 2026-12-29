#include "TypstLibrary.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QLibrary>
#include <mutex>

#include "TypstFunctions.h"

namespace xqt::typst {

namespace {
QString tr(const char* text) { return QCoreApplication::translate("Typst", text); }

struct Opened {
    std::unique_ptr<Functions> functions;
    QString path, why;
};
const Opened& opened() {
    static const Opened once = [] {
        Opened o;
        const QString dir = QCoreApplication::instance() ? QCoreApplication::applicationDirPath() : QString();
        o.functions = openLibrary(libraryCandidates(dir, qEnvironmentVariable("XQT_RUST_LIBRARY")), &o.path, &o.why);
        return o;
    }();
    return once;
}

#if defined(Q_OS_WIN)
constexpr const char* NAME = "xqt_rust.dll";
#elif defined(Q_OS_MACOS)
constexpr const char* NAME = "libxqt_rust.dylib";
#else
constexpr const char* NAME = "libxqt_rust.so";
#endif
}  // namespace

QStringList libraryCandidates(const QString& appDir, const QString& env) {
    if (!env.isEmpty()) {
        return {env};
    }
    const QString name = QString::fromLatin1(NAME);
    QStringList list;
    if (!appDir.isEmpty()) {
#ifdef Q_OS_MACOS
        list << QDir::cleanPath(appDir + QStringLiteral("/../Frameworks/") + name);  // (the app bundle)
#endif
        list << QDir::cleanPath(appDir + QStringLiteral("/../lib/xournal-qt/") + name) << QDir(appDir).filePath(name);
    }
    list << name;
    return list;
}

std::unique_ptr<Functions> openLibrary(const QStringList& candidates, QString* path, QString* why) {
    QString reason = tr("The Typst library (%1) was not found.").arg(QString::fromLatin1(NAME));
    for (const QString& candidate: candidates) {
        if (QFileInfo(candidate).isAbsolute() && !QFileInfo::exists(candidate)) {
            continue;
        }
        QLibrary lib(candidate);
        // (it has threads of its own that may still run: it stays until the program ends)
        lib.setLoadHints(QLibrary::PreventUnloadHint);
        if (!lib.load()) {
            if (QFileInfo(candidate).isAbsolute()) {
                reason = tr("The Typst library cannot be opened: %1").arg(lib.errorString());
            }
            continue;
        }
        auto f = std::make_unique<Functions>();
        bool all = true;
        const auto get = [&](auto& function, const char* name) {
            function = reinterpret_cast<std::remove_reference_t<decltype(function)>>(lib.resolve(name));
            all = all && function;
        };
        get(f->abiVersion, "xqt_rust_abi_version");
        if (f->abiVersion && f->abiVersion() != XQT_RUST_ABI_VERSION) {
            reason = tr("The Typst library %1 belongs to another version of the app.").arg(candidate);
            continue;
        }
        get(f->bytesFree, "xqt_rust_bytes_free");
        get(f->stringFree, "xqt_rust_string_free");
        get(f->version, "xqt_typst_version");
        get(f->abandoned, "xqt_typst_abandoned");
        get(f->engineNew, "xqt_typst_engine_new");
        get(f->engineFree, "xqt_typst_engine_free");
        get(f->cancel, "xqt_typst_cancel");
        get(f->compile, "xqt_typst_compile");
        get(f->resultFree, "xqt_typst_result_free");
        get(f->takeDocument, "xqt_typst_take_document");
        get(f->documentFree, "xqt_typst_document_free");
        get(f->placeAt, "xqt_typst_place_at");
        get(f->spotOf, "xqt_typst_spot_of");
        get(f->suggest, "xqt_typst_suggest");
        get(f->describe, "xqt_typst_describe");
        get(f->definition, "xqt_typst_definition");
        get(f->landmarks, "xqt_typst_landmarks");
        get(f->documentPdf, "xqt_typst_document_pdf");
        get(f->installPackage, "xqt_typst_install_package");
        get(f->packageCache, "xqt_typst_package_cache");
        if (!all) {
            reason = tr("The library %1 was built without Typst.").arg(candidate);
            continue;
        }
        if (path) {
            *path = lib.fileName();
        }
        return f;
    }
    if (why) {
        *why = reason;
    }
    return nullptr;
}

const Functions* library(QString* why) {
    const Opened& o = opened();
    if (why) {
        *why = o.why;
    }
    return o.functions.get();
}
QString libraryPath() { return opened().path; }
QString typstVersion() { return opened().functions ? QString::fromUtf8(opened().functions->version()) : QString(); }

}  // namespace xqt::typst
