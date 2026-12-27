/*
 * xournal-qt: "Copy files I open into the library" (a setting, off by default; qt/docs/features/library.md, "Files
 * opened from elsewhere"): a file given to the app from outside its libraries (the Open dialog, a file manager, the
 * command line) is copied into the default library's folder "Imported", and the copy is opened. The copies are made off
 * the UI thread. Which file a copy was made from is kept in the library's config folder ("imported.json"), so the same
 * file opened again shows its copy, with what was written on it. The first such file asks whether to copy; the answer
 * is the setting. A file whose name is in the library already, but not as that copy (it was moved, or either file was
 * changed since), is asked about: open the library's, or copy it once more.
 *
 * @license GNU GPLv2 or later
 */
#include <algorithm>
#include <mutex>
#include <optional>
#include <utility>

#include <QCoreApplication>
#include <QDateTime>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>

#include "session/FileIo.h"
#include "shell/DocumentFiles.h"
#include "shell/JsonFile.h"
#include "shell/Library.h"
#include "shell/LibraryModel.h"
#include "shell/SettingsModel.h"
#include "shell/TabManager.h"

#include "AppController.h"
#include "AppServices.h"

using namespace xqt;

namespace {
constexpr const char* IMPORTED = "Imported";  // (a fixed name in every language, as Stickers and Templates)

QString qstr(const fs::path& p) { return QString::fromStdString(p.string()); }

/// The file a copy was made from, as it was then
QJsonObject originOf(const QFileInfo& file) {
    return {{"from", file.absoluteFilePath()},
            {"size", static_cast<double>(file.size())},
            {"modified", static_cast<double>(file.lastModified().toMSecsSinceEpoch())}};
}

/// A document of a library with a file named as the one to copy
struct Found {
    fs::path main;    ///< the document's file to open
    fs::path folder;  ///< (in the library: "" for its root)
    QString library;
    bool same = false;  ///< the same size too
};

/// The best one: with the same size, else the one changed last
std::optional<Found> findNamed(const fs::path& file, const std::vector<Library>& libraries) {
    std::error_code ec;
    const auto size = fs::file_size(file, ec);
    std::optional<Found> best;
    fs::file_time_type bestTime{};
    for (const Library& lib: libraries) {
        for (const DocumentItem& item: DocumentFiles::scanRecursive(lib.root(), DocumentFiles::TextFiles)) {
            for (const fs::path& f: {item.xopp, item.pdf, item.md, item.image, item.other}) {
                if (f.empty() || f.filename() != file.filename()) {
                    continue;
                }
                const bool same = fs::file_size(f, ec) == size && !ec;
                const auto time = fs::last_write_time(f, ec);
                if (!best || (same && !best->same) || (same == best->same && time > bestTime)) {
                    best = Found{item.main(), lib.relative(item.folder()), lib.name(), same};
                    bestTime = time;
                }
            }
        }
    }
    return best;
}

/// The copy of `file` in `folder`: the one made before from the same file, else a new one; empty with `error` set, or
/// with `found` when a file of its name is in `libraries` (`another`: not looked for, always a new copy)
fs::path copyOf(const fs::path& file, const fs::path& folder, const fs::path& record,
                const std::vector<Library>& libraries, bool another, std::optional<Found>& found, std::string& error) {
    static std::mutex mtx;  // (two files opened one after the other: one record)
    std::lock_guard lock(mtx);
    std::error_code ec;
    const QJsonObject before = readJsonObject(record);
    const QJsonObject origin = originOf(QFileInfo(qstr(file)));
    QJsonObject known;
    for (auto it = before.begin(); it != before.end(); ++it) {
        const fs::path copy = folder / it.key().toStdString();
        if (!fs::is_regular_file(copy, ec)) {
            continue;  // (moved, renamed or deleted: forgotten)
        }
        if (!another && it.value().toObject() == origin) {
            return DocumentFiles::itemOf(copy).main();  // (with the notes made beside it since)
        }
        known.insert(it.key(), it.value());
    }
    if (!another && (found = findNamed(file, libraries))) {
        return {};
    }
    fs::create_directories(folder, ec);
    const auto result = DocumentFiles::import(file, folder, DocumentFiles::TextFiles);
    if (!result.ok || !result.item.valid()) {
        error = result.error.empty() ? "\"" + file.filename().string() + "\" could not be copied." : result.error;
        return {};
    }
    const fs::path copy = result.item.main();
    known.insert(QString::fromStdString(copy.filename().string()), origin);
    fileio::writeFileAtomically(qstr(record), QJsonDocument(known).toJson());
    return copy;
}
}  // namespace

bool AppController::fromOutside(const QString& path) const {
#ifdef Q_OS_ANDROID
    return false;  // (other apps' files are copied there anyway: receiveFiles)
#else
    const fs::path file = fs::path(QFileInfo(path).absoluteFilePath().toStdString());
    std::error_code ec;
    if (!fs::is_regular_file(file, ec) || QFileInfo(path).suffix().compare(QLatin1String("zip"), Qt::CaseInsensitive) == 0 ||
        DocumentFiles::isOtherFile(file) || tabs->indexOfFile(file) >= 0) {
        return false;
    }
    // In one of the libraries (of the standard folder, kept in the list, or shown): it is where it belongs. Downloads
    // is one only for a look: its files are short-lived.
    const QVariantList all = libraries();
    const fs::path real = fs::weakly_canonical(file, ec);  // (reached through a symbolic link)
    return std::none_of(all.begin(), all.end(), [&](const QVariant& entry) {
        const QVariantMap lib = entry.toMap();
        const Library l(fs::path(lib.value("path").toString().toStdString()));
        return !lib.value("downloads").toBool() && (l.contains(file) || (!real.empty() && l.contains(real)));
    });
#endif
}

void AppController::openGiven(const QStringList& paths) {
    const bool copy = settingsView->get("copyOpenedFiles").toBool();
    const bool ask = !copy && !settingsView->get("copyOpenedFilesAsked").toBool();
    QStringList outside;
    for (const QString& p: paths) {
        if ((copy || ask) && fromOutside(p)) {
            outside << QFileInfo(p).absoluteFilePath();
        } else {
            openPath(p);
        }
    }
    if (outside.isEmpty()) {
        return;
    }
    if (ask) {
        waitingForCopyAnswer += outside;
        waitingForCopyAnswer.removeDuplicates();
        Q_EMIT openQuestionChanged();
        return;
    }
    openCopies(outside);
}

QVariantMap AppController::openQuestion() const {
    if (!waitingForCopyAnswer.isEmpty()) {
        return {{"kind", "copy"}, {"name", QFileInfo(waitingForCopyAnswer.first()).fileName()}};
    }
    if (!waitingInLibrary.empty()) {
        const InLibrary& f = waitingInLibrary.front();
        return {{"kind", "exists"},
                {"name", QFileInfo(f.from).fileName()},
                {"same", f.same},
                {"library", f.library},
                {"folder", f.folder}};
    }
    return {};
}

void AppController::answerOpenQuestion(const QString& answer) {
    if (waitingForCopyAnswer.isEmpty()) {
        if (waitingInLibrary.empty()) {
            return;
        }
        const InLibrary f = waitingInLibrary.front();
        waitingInLibrary.erase(waitingInLibrary.begin());
        Q_EMIT openQuestionChanged();
        if (answer == QLatin1String("existing")) {
            Q_EMIT filesReceived(openPath(qstr(f.existing)) ? 1 : 0);
        } else if (answer == QLatin1String("another")) {
            openCopies({f.from}, true);
        }
        return;
    }
    const QStringList files = std::exchange(waitingForCopyAnswer, {});
    settingsView->set("copyOpenedFiles", answer == QLatin1String("copy"));
    settingsView->set("copyOpenedFilesAsked", true);  // (also when the setting stays as it was)
    Q_EMIT openQuestionChanged();
    openGiven(files);
}

void AppController::openCopies(const QStringList& outside, bool another) {
    const Library lib(Library::defaultRoot());
    const fs::path folder = lib.root() / IMPORTED;
    const fs::path record = lib.configDir() / "imported.json";
    const QString place = lib.name();
    // Where a file of the same name is looked for: the default library, and the one shown (not Downloads)
    std::vector<Library> searched{lib};
    if (const Library* shown = library->library(); shown && !shown->isTemporary() && !lib.contains(shown->root())) {
        searched.push_back(*shown);
    }
    QPointer<AppController> self(this);
    appServices->jobs().start([self, outside, folder, record, place, searched, another] {
        std::vector<fs::path> open;
        std::vector<InLibrary> ask;
        QStringList errors;
        int copies = 0;
        for (const QString& p: outside) {
            std::string error;
            std::optional<Found> found;
            fs::path copy = copyOf(fs::path(p.toStdString()), folder, record, searched, another, found, error);
            if (found) {
                ask.push_back({p, found->main, found->same, found->library, qstr(found->folder)});
                continue;
            }
            if (copy.empty()) {
                errors << QString::fromStdString(error);
                copy = fs::path(p.toStdString());  // (it is opened where it is, and said so)
            } else {
                ++copies;
            }
            open.push_back(std::move(copy));
        }
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, open, ask, errors, copies, place] {
            if (!self) {
                return;
            }
            self->library->refresh();
            int opened = 0;
            for (const fs::path& f: open) {
                opened += self->openPath(qstr(f)) ? 1 : 0;
            }
            if (!errors.isEmpty()) {
                Q_EMIT self->message(tr("Not copied into the library"),
                                     tr("The file is opened where it is: changes are saved into it.") + "\n\n" +
                                             errors.join('\n'),
                                     true);
            }
            if (copies > 0 && opened > 0) {
                Q_EMIT self->pageActionDone(tr("A copy is open: it is in the library “%1”, in the folder “%2”")
                                                    .arg(place, QString::fromLatin1(IMPORTED)),
                                            false);
            }
            if (!ask.empty()) {
                self->waitingInLibrary.insert(self->waitingInLibrary.end(), ask.begin(), ask.end());
                Q_EMIT self->openQuestionChanged();
            }
            if (!open.empty()) {
                Q_EMIT self->filesReceived(opened);
            }
        }, Qt::QueuedConnection);
    }, BackgroundJobs::Priority::Normal);
}
