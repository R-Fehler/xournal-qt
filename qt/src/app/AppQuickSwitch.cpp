/*
 * xournal-qt: the quick switcher (qt/docs/features/library.md, "Going to a document or a library"): what its list holds
 * (shell/QuickSwitch.h), and the way to the entry chosen.
 *
 * @license GNU GPLv2 or later
 */
#include <algorithm>

#include <QCoreApplication>
#include <QPointer>

#include "AppController.h"
#include "AppServices.h"
#include "BackgroundJobs.h"
#include "session/DocumentSession.h"
#include "shell/DocumentFiles.h"
#include "shell/Library.h"
#include "shell/LibraryModel.h"
#include "shell/QuickSwitch.h"
#include "shell/RecentFiles.h"
#include "shell/TabManager.h"

using namespace xqt;

namespace {
QString qstr(const fs::path& p) { return QString::fromStdString(p.string()); }
struct KnownLibrary {
    fs::path root;
    QString name;
};
}  // namespace

QObject* AppController::quickSwitchModel() const { return quickSwitch; }

void AppController::prepareQuickSwitch() {
    using Entry = QuickSwitchModel::Entry;
    std::vector<KnownLibrary> known;
    std::vector<Entry> list;
    std::vector<Entry> places;
    std::vector<QuickSwitchModel::Source> sources;
    auto addLibrary = [&](const fs::path& root, const QString& name, bool elsewhere) {
        Entry e;
        e.group = QuickSwitchModel::Libraries;
        e.name = name;
        e.place = elsewhere ? displayPath(qstr(root)) : QString();
        e.path = qstr(root);
        e.kind = elsewhere ? QStringLiteral("folder") : QStringLiteral("library");
        places.push_back(std::move(e));
        known.push_back({root, name});
    };
    for (const QVariant& v: libraries()) {
        const QVariantMap m = v.toMap();
        const fs::path root = fs::path(m["path"].toString().toStdString());
        const bool downloads = m["downloads"].toBool();
        const bool current = m["current"].toBool();
        addLibrary(root, m["name"].toString(), downloads || m["external"].toBool());
        // The Downloads folder is no place of documents of one's own (and the phone asks before it may be read): only
        // while it is the library shown. The library shown comes first.
        if (!downloads || current) {
            const unsigned include = Library(root).showFilter().text || (current && library->showFilter().text)
                                             ? DocumentFiles::TextFiles
                                             : DocumentFiles::Documents;
            sources.insert(current ? sources.begin() : sources.end(), {root, m["name"].toString(), include});
        }
    }

    // Where a file is: "<library>/<folder>", outside the libraries its folder
    auto placeOf = [&](const fs::path& file) {
        const fs::path dir = file.parent_path();
        const KnownLibrary* in = nullptr;
        fs::path inside;
        for (const KnownLibrary& l: known) {
            const fs::path rel = dir.lexically_relative(l.root);
            if (!rel.empty() && *rel.begin() != ".." && (!in || l.root.string().size() > in->root.string().size())) {
                in = &l;
                inside = rel;
            }
        }
        return !in ? displayPath(qstr(dir)) : inside == "." ? in->name : in->name + u'/' + qstr(inside);
    };
    // The open documents, the ones used last first. The one on the screen comes last: one wants another (on the home
    // screen it is the document to go back to)
    const auto order = tabsByUse();
    for (const int i: order) {
        const DocumentSession* s = tabs->session(i);
        if (!s) {
            continue;
        }
        Entry e;
        e.group = QuickSwitchModel::Open;
        e.tab = i;
        e.name = tabTitle(i);
        e.modified = s->isModified();
        if (const fs::path file = s->documentFile(); !file.empty()) {
            e.path = qstr(file);
            e.place = placeOf(file);
            e.kind = QString::fromLatin1(DocumentFiles::itemOf(file, DocumentFiles::AllFiles).kindName());
        }
        list.push_back(std::move(e));
    }
    if (!home && list.size() > 1) {
        std::rotate(list.begin(), list.begin() + 1, list.end());
    }
    recent->refresh();
    for (int row = 0; row < recent->rowCount(); ++row) {
        const QModelIndex m = recent->index(row);
        Entry e;
        e.path = recent->data(m, RecentFiles::PathRole).toString();
        if (recent->data(m, RecentFiles::IsLibraryRole).toBool()) {
            // (a folder that was opened as a library, and is not in the list of libraries)
            const fs::path root = Library(fs::path(e.path.toStdString())).root();
            if (std::none_of(known.begin(), known.end(), [&](const KnownLibrary& l) { return l.root == root; })) {
                addLibrary(root, recent->data(m, RecentFiles::NameRole).toString(), true);
            }
            continue;
        }
        e.group = QuickSwitchModel::Recent;
        e.name = recent->data(m, RecentFiles::NameRole).toString();
        e.place = placeOf(fs::path(e.path.toStdString()));
        e.kind = recent->data(m, RecentFiles::KindRole).toString();
        list.push_back(std::move(e));
    }
    std::move(places.begin(), places.end(), std::back_inserter(list));
    quickSwitch->setFuzzy(library->fuzzySearch());
    quickSwitch->setQuery({});
    quickSwitch->setEntries(std::move(list));

    // The libraries' documents: what was found the last time is there at once, and is read anew behind it
    if (quickSwitch->reading()) {
        return;
    }
    quickSwitch->setReading(true);
    appServices->jobs().start(
            [self = QPointer<AppController>(this), sources = std::move(sources), stop = quickSwitchStop] {
                auto found = QuickSwitchModel::scan(sources, *stop);
                if (*stop) {
                    return;
                }
                QMetaObject::invokeMethod(qApp, [self, found = std::move(found)]() mutable {
                    if (self) {
                        self->quickSwitch->setDocuments(std::move(found));
                        self->quickSwitch->setReading(false);
                    }
                });
            },
            BackgroundJobs::Priority::Normal);
}

void AppController::openQuickSwitch(int row) {
    const QuickSwitchModel::Entry* chosen = quickSwitch->at(row);
    if (!chosen) {
        return;
    }
    const QuickSwitchModel::Entry e = *chosen;  // (the list may change on the way)
    switch (e.group) {
        case QuickSwitchModel::Open:
            setCurrentTab(e.tab);
            setHomeVisible(false);
            break;
        case QuickSwitchModel::Recent:
        case QuickSwitchModel::Documents:
            openListed({e.path});
            break;
        case QuickSwitchModel::Libraries:
            if (library->library() && library->library()->root() == Library(fs::path(e.path.toStdString())).root()) {
                setHomeVisible(true);
            } else {
                openLibraryAt(e.path);
            }
            break;
    }
}
