/*
 * xournal-qt: "Copy files I open into the library" (a setting, off by default; qt/docs/features/library.md, "Files
 * opened from elsewhere"): a file given to the app from outside its libraries (the Open dialog, a file manager, the
 * command line) is copied into the default library's folder "Imported", and the copy is opened. The copies are made off
 * the UI thread. Which file a copy was made from is kept in the library's config folder ("imported.json"), so the same
 * file opened again shows its copy, with what was written on it. The first such file asks whether to copy; the answer
 * is the setting.
 *
 * @license GNU GPLv2 or later
 */
#include <algorithm>
#include <mutex>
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

/// The copy of `file` in `folder`: the one made before from the same file, else a new one; empty with `error` set
fs::path copyOf(const fs::path& file, const fs::path& folder, const fs::path& record, std::string& error) {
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
        if (it.value().toObject() == origin) {
            return DocumentFiles::itemOf(copy).main();  // (with the notes made beside it since)
        }
        known.insert(it.key(), it.value());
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
    return {};
}

void AppController::answerOpenQuestion(const QString& answer) {
    if (waitingForCopyAnswer.isEmpty()) {
        return;
    }
    const QStringList files = std::exchange(waitingForCopyAnswer, {});
    settingsView->set("copyOpenedFiles", answer == QLatin1String("copy"));
    settingsView->set("copyOpenedFilesAsked", true);  // (also when the setting stays as it was)
    Q_EMIT openQuestionChanged();
    openGiven(files);
}

void AppController::openCopies(const QStringList& outside) {
    const Library lib(Library::defaultRoot());
    const fs::path folder = lib.root() / IMPORTED;
    const fs::path record = lib.configDir() / "imported.json";
    const QString place = lib.name();
    QPointer<AppController> self(this);
    appServices->jobs().start([self, outside, folder, record, place] {
        std::vector<fs::path> open;
        QStringList errors;
        int copies = 0;
        for (const QString& p: outside) {
            std::string error;
            fs::path copy = copyOf(fs::path(p.toStdString()), folder, record, error);
            if (copy.empty()) {
                errors << QString::fromStdString(error);
                copy = fs::path(p.toStdString());  // (it is opened where it is, and said so)
            } else {
                ++copies;
            }
            open.push_back(std::move(copy));
        }
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, open, errors, copies, place] {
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
            Q_EMIT self->filesReceived(opened);
        }, Qt::QueuedConnection);
    }, BackgroundJobs::Priority::Normal);
}
