#include "TypstInfo.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QStringList>
#include <QTemporaryDir>

#include "RustTypesetter.h"
#include "TypstLibrary.h"

namespace xqt::typst {

Report describe() {
    Report r;
    QStringList out;
    const auto finish = [&] {
        out << (r.ok ? QStringLiteral("typst: ready") : QStringLiteral("typst: not ready"));
        r.text = (out.join(u'\n') + u'\n').toStdString();
        return r;
    };
    QString why;
    const std::unique_ptr<Typesetter> typesetter = makeRustTypesetter(&why);
    if (!typesetter) {
        out << QStringLiteral("library: not found (%1)").arg(why);
        return finish();
    }
    out << QStringLiteral("library: found (%1, Typst %2)").arg(libraryPath(), typstVersion());

    // (a folder with a space and an umlaut: paths go through the library and back)
    const QTemporaryDir folder(QDir::tempPath() + QStringLiteral("/xqt typst \u00fc XXXXXX"));
    QFile chapter(folder.filePath(QStringLiteral("chapter.typ")));
    if (!folder.isValid() || !chapter.open(QIODevice::WriteOnly)) {
        out << QStringLiteral("sample: no temporary folder (%1)").arg(folder.errorString());
        return finish();
    }
    chapter.write("= Second page\n");
    chapter.close();
    Request request;
    request.text = QStringLiteral("= Sample\n$ sum_(i=1)^n i = (n(n+1))/2 $\n#pagebreak()\n#include \"chapter.typ\"\n");
    request.file = fs::path(folder.filePath(QStringLiteral("main.typ")).toStdString());
    request.limitMs = 60000;
    QElapsedTimer timer;
    timer.start();
    const Result result = typesetter->typeset(request);
    const qint64 ms = timer.elapsed();
    for (const Diagnostic& d: result.diagnostics) {
        out << QStringLiteral("  %1: %2").arg(d.error ? QStringLiteral("error") : QStringLiteral("warning"), d.message);
    }
    const bool watched = result.files.size() == 1 && QFile::exists(result.files.front());
    out << QStringLiteral("sample: %1 pages, a PDF of %2 bytes, %3 ms; it read %4")
                    .arg(result.pages.size())
                    .arg(result.pdf.size())
                    .arg(ms)
                    .arg(result.files.empty() ? QStringLiteral("no file") : result.files.front());
    r.ok = result.status == Status::Ok && result.pages.size() == 2 && result.pdf.starts_with("%PDF-") && watched;
    return finish();
}

}  // namespace xqt::typst
