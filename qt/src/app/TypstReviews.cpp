#include "TypstReviews.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QRegularExpression>
#include <algorithm>

#include "model/Document.h"
#include "session/DetachedDocument.h"
#include "session/HybridPdf.h"

namespace xqt::typst::review {

namespace {
QString qpath(const fs::path& p) { return QString::fromStdString(p.string()); }
const QString TIME = QStringLiteral("yyyy-MM-dd HH.mm");

fs::path freeIn(const fs::path& folder, const QString& stem) {
    fs::path path = folder / (stem + QStringLiteral(".pdf")).toStdString();
    for (int n = 2; fs::exists(path) && n < 10000; ++n) {
        path = folder / QStringLiteral("%1 (%2).pdf").arg(stem).arg(n).toStdString();
    }
    return path;
}

bool copyFile(const fs::path& from, const fs::path& to, QString& error) {
    std::error_code ec;
    fs::create_directories(to.parent_path(), ec);
    // (to a name of its own first: a copy that fails half way leaves nothing under the real name)
    const fs::path part = to.string() + ".part";
    fs::copy_file(from, part, fs::copy_options::overwrite_existing, ec);
    if (!ec) {
        fs::rename(part, to, ec);
    }
    if (ec) {
        fs::remove(part, ec);
        error = QObject::tr("The copy could not be written in %1.").arg(qpath(to.parent_path()));
        return false;
    }
    return true;
}
}  // namespace

namespace {
/// Its file's time as that in its name (to the minute): a save later on is seen (list)
void madeAt(const fs::path& copy, const QDateTime& when) {
    QFile f(qpath(copy));
    if (f.open(QIODevice::ReadWrite | QIODevice::ExistingOnly)) {
        f.setFileTime(QDateTime::fromString(when.toString(TIME), TIME), QFileDevice::FileModificationTime);
    }
}
}  // namespace

fs::path folderOf(const fs::path& main) { return main.parent_path() / ".review"; }

fs::path freeName(const fs::path& folder, const fs::path& main, const QDateTime& when) {
    return freeIn(folder, QString::fromStdString(main.stem().string()) + u' ' + when.toString(TIME));
}

std::vector<Copy> list(const fs::path& main) {
    std::vector<Copy> out;
    const fs::path folder = folderOf(main);
    std::error_code ec;
    if (!fs::is_directory(folder, ec)) {
        return out;
    }
    const QString stem = QString::fromStdString(main.stem().string());
    static const QRegularExpression time(QStringLiteral(" (\\d{4}-\\d\\d-\\d\\d \\d\\d\\.\\d\\d)( \\(\\d+\\))?\\.pdf$"));
    for (const auto& e: fs::directory_iterator(folder, ec)) {
        const QString name = QString::fromStdString(e.path().filename().string());
        if (!e.is_regular_file() || !name.startsWith(stem + u' ') || !name.endsWith(QStringLiteral(".pdf"))) {
            continue;
        }
        Copy c;
        c.path = e.path();
        const QRegularExpressionMatch m = time.match(name);
        c.made = m.hasMatch() ? QDateTime::fromString(m.captured(1), TIME) : QDateTime();
        if (!c.made.isValid()) {
            c.made = QFileInfo(qpath(e.path())).lastModified();
        }
        // Written on: saved since it was made (make() sets its time to that in its name, a save to a later one)
        c.notes = m.hasMatch() && QFileInfo(qpath(e.path())).lastModified() > c.made.addMSecs(500);
        out.push_back(std::move(c));
    }
    std::sort(out.begin(), out.end(), [](const Copy& a, const Copy& b) {
        return a.made != b.made ? a.made > b.made : a.path.filename() > b.path.filename();
    });
    return out;
}

fs::path make(const fs::path& main, const fs::path& pdf, QString& error, const QDateTime& now) {
    std::error_code ec;
    if (pdf.empty() || !fs::is_regular_file(pdf, ec)) {
        error = QObject::tr("There are no pages to copy yet.");
        return {};
    }
    // A PDF with notes from the start: notes written on it are saved into it, without asking where (a plain PDF would
    // ask, and suggest "name.notes.pdf" beside it)
    const fs::path to = freeName(folderOf(main), main, now);
    const fs::path plain = to.string() + ".plain";
    if (!copyFile(pdf, plain, error)) {
        return {};
    }
    auto doc = newDetachedDocument();
    bool written = doc->readPdf(plain, /*initPages=*/true, /*attachToDocument=*/false);
    if (written) {
        HybridPdf::WriteOptions options;
        options.compact = true;
        written = HybridPdf::write(*doc, to, {}, npos, {}, options).ok;
    }
    doc.reset();
    if (!written) {
        fs::remove(to, ec);
        fs::rename(plain, to, ec);  // (a plain copy still: saving asks then)
        if (ec) {
            error = QObject::tr("The copy could not be written in %1.").arg(qpath(to.parent_path()));
            return {};
        }
        madeAt(to, now);
        return to;
    }
    fs::remove(plain, ec);
    madeAt(to, now);
    return to;
}

fs::path copyTo(const fs::path& copy, const fs::path& folder, QString& error) {
    const fs::path to = freeIn(folder, QString::fromStdString(copy.stem().string()));
    return copyFile(copy, to, error) ? to : fs::path();
}

}  // namespace xqt::typst::review
