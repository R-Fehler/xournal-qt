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
#include "shell/SystemApps.h"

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

bool isCopy(const fs::path& pdf, fs::path* main) {
    static const QRegularExpression name(QStringLiteral("^(.+) \\d{4}-\\d\\d-\\d\\d \\d\\d\\.\\d\\d( \\(\\d+\\))?\\.pdf$"));
    if (pdf.parent_path().filename() != ".review") {
        return false;
    }
    const QRegularExpressionMatch m = name.match(QString::fromStdString(pdf.filename().string()));
    if (!m.hasMatch()) {
        return false;
    }
    if (main) {
        *main = pdf.parent_path().parent_path() / (m.captured(1) + QStringLiteral(".typ")).toStdString();
    }
    return true;
}

fs::path sourcesOf(const fs::path& copy) {
    fs::path p = copy;
    return p.replace_extension(".source");
}

Sources readSources(const fs::path& copy) {
    Sources out;
    fs::path main;
    const fs::path folder = sourcesOf(copy);
    std::error_code ec;
    if (!isCopy(copy, &main) || !fs::is_directory(folder, ec)) {
        return out;
    }
    for (auto it = fs::recursive_directory_iterator(folder, ec); !ec && it != fs::recursive_directory_iterator();
         it.increment(ec)) {
        if (!it->is_regular_file()) {
            continue;
        }
        QFile f(qpath(it->path()));
        if (!f.open(QIODevice::ReadOnly)) {
            continue;
        }
        const QString name = QString::fromStdString(it->path().lexically_relative(folder).generic_string());
        out[name == QString::fromStdString(main.filename().string()) ? QString() : name] = QString::fromUtf8(f.readAll());
    }
    return out;
}

std::vector<std::pair<fs::path, fs::path>> hold(const fs::path& copy) {
    std::vector<std::pair<fs::path, fs::path>> moved;
    const fs::path aside = copy.parent_path() / ".resolved";
    std::error_code ec;
    fs::create_directories(aside, ec);
    for (const fs::path& p: {copy, sourcesOf(copy)}) {
        if (!fs::exists(p, ec)) {
            continue;
        }
        const fs::path to = aside / p.filename();
        fs::remove_all(to, ec);
        fs::rename(p, to, ec);
        if (!ec) {
            moved.emplace_back(p, to);
        }
    }
    return moved;
}

void release(const fs::path& folder) {
    const fs::path aside = folder / ".resolved";
    std::error_code ec;
    if (!fs::is_directory(aside, ec)) {
        return;
    }
    for (const auto& e: fs::directory_iterator(aside, ec)) {
        if (!SystemApps::canTrash() || !SystemApps::instance().moveToTrash(qpath(e.path()))) {
            std::error_code gone;
            fs::remove_all(e.path(), gone);
        }
    }
    fs::remove(aside, ec);  // (empty now)
}

bool restore(const std::vector<std::pair<fs::path, fs::path>>& moved) {
    bool all = !moved.empty();
    for (const auto& [was, there]: moved) {
        std::error_code ec;
        fs::create_directories(was.parent_path(), ec);
        fs::rename(there, was, ec);
        all = all && !ec;
    }
    return all;
}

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

fs::path make(const fs::path& main, const fs::path& pdf, const Sources& sources, QString& error, const QDateTime& now) {
    std::error_code ec;
    if (pdf.empty() || !fs::is_regular_file(pdf, ec)) {
        error = QObject::tr("There are no pages to copy yet.");
        return {};
    }
    // A PDF with notes from the start: notes written on it are saved into it, without asking where (a plain PDF would
    // ask, and suggest "name.notes.pdf" beside it)
    const fs::path to = freeName(folderOf(main), main, now);
    // The texts it is made of (a copy that has none still works: its pages are then found in the source as it is now)
    for (const auto& [name, text]: sources) {
        const fs::path file = sourcesOf(to) / (name.isEmpty() ? main.filename() : fs::path(name.toStdString()));
        std::error_code ec;
        fs::create_directories(file.parent_path(), ec);
        QFile f(qpath(file));
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            f.write(text.toUtf8());
        }
    }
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
