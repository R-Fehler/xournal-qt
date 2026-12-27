#include "LibraryTree.h"

#include <algorithm>
#include <utility>

#include "DocumentFiles.h"
#include "LibraryModel.h"

namespace xqt {

namespace {
QString qstr(const fs::path& p) { return QString::fromStdString(p.string()); }
/// A loop of symbolic links would be unfolded for ever (as in DocumentFiles::scanRecursive)
constexpr int DEEPEST = 32;
}  // namespace

LibraryTreeModel::LibraryTreeModel(QObject* parent): QAbstractListModel(parent) {}
LibraryTreeModel::~LibraryTreeModel() = default;

QObject* LibraryTreeModel::libraryObject() const { return library; }

void LibraryTreeModel::setLibraryObject(QObject* o) {
    auto* l = qobject_cast<LibraryModel*>(o);
    if (l == library) {
        return;
    }
    if (library) {
        library->disconnect(this);
    }
    library = l;
    expanded.clear();
    if (library) {
        connect(library, &LibraryModel::libraryChanged, this, [this] {
            expanded.clear();  // (another library: its folders are its own)
            followCurrent(true);
            refresh();
        });
        connect(library, &LibraryModel::filesChanged, this, &LibraryTreeModel::refresh);
        connect(library, &LibraryModel::folderChanged, this, [this] {
            if (follows) {
                followCurrent(true);
            }
        });
    }
    Q_EMIT libraryChanged();
    followCurrent(true);
    refresh();
}

void LibraryTreeModel::setActive(bool on) {
    if (on == isActive) {
        return;
    }
    isActive = on;
    Q_EMIT activeChanged();
    if (on && stale) {
        refresh();
    }
}

void LibraryTreeModel::setFollowsGrid(bool on) {
    if (on != follows) {
        follows = on;
        Q_EMIT followsGridChanged();
        followCurrent(true);
    }
}

void LibraryTreeModel::setCurrentFile(const QString& path) {
    if (path != file) {
        file = path;
        Q_EMIT currentFileChanged();
        followCurrent(true);
    }
}

void LibraryTreeModel::setExpanded(const QString& folder, bool on) {
    if (on ? expanded.insert(folder).second : expanded.erase(folder) > 0) {
        refresh();
    }
}

void LibraryTreeModel::unfoldAbove(const QString& folder) {
    for (qsizetype slash = folder.indexOf(u'/'); slash >= 0; slash = folder.indexOf(u'/', slash + 1)) {
        expanded.insert(folder.left(slash));
    }
}

void LibraryTreeModel::reveal(const QString& folder) {
    const size_t before = expanded.size();
    unfoldAbove(folder);
    if (expanded.size() != before) {
        refresh();
    }
}

void LibraryTreeModel::followCurrent(bool unfold) {
    const size_t before = expanded.size();
    if (unfold && library && library->available()) {
        if (follows) {
            const QString folder = library->folder();
            unfoldAbove(folder);
            if (!folder.isEmpty()) {
                expanded.insert(folder);  // (what the grid shows is listed here, too)
            }
        } else if (!file.isEmpty() && library->containsPath(file)) {
            const QString folder = library->relativeFolder(qstr(fs::path(file.toStdString()).parent_path()));
            unfoldAbove(folder);
            if (!folder.isEmpty()) {
                expanded.insert(folder);
            }
        }
    }
    if (expanded.size() != before) {
        refresh();
        return;
    }
    const int now = findCurrent();
    if (now != current) {
        const int was = current;
        current = now;
        for (const int row: {was, now}) {
            if (row >= 0 && row < count()) {
                Q_EMIT dataChanged(index(row), index(row), {CurrentRole});
            }
        }
        Q_EMIT currentRowChanged();
    }
}

int LibraryTreeModel::findCurrent() const {
    if (!library || !library->available()) {
        return -1;
    }
    for (size_t i = 0; i < rows.size(); ++i) {
        const Row& r = rows[i];
        if (follows ? r.isFolder && r.folder == library->folder() : !r.isFolder && !file.isEmpty() && r.path == file) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int LibraryTreeModel::rowOf(const QString& path) const {
    const auto it = std::find_if(rows.begin(), rows.end(), [&](const Row& r) { return r.path == path; });
    return it == rows.end() ? -1 : static_cast<int>(it - rows.begin());
}

void LibraryTreeModel::list(const fs::path& dir, const QString& relative, int depth, std::vector<Row>& into) const {
    const unsigned include = library->showFilter().include();
    const auto listing = DocumentFiles::scan(dir, include);
    for (const fs::path& f: listing.folders) {
        Row r;
        r.isFolder = true;
        r.name = QString::fromStdString(f.filename().string());
        r.path = qstr(f);
        r.folder = relative.isEmpty() ? r.name : relative + u'/' + r.name;
        r.depth = depth;
        const auto inside = DocumentFiles::scan(f, include);
        r.hasChildren = !inside.folders.empty() ||
                        std::any_of(inside.items.begin(), inside.items.end(),
                                    [this](const DocumentItem& i) { return library->shown(i); });
        r.expanded = r.hasChildren && depth < DEEPEST && expanded.count(r.folder) > 0;
        const bool unfolded = r.expanded;
        const QString folder = r.folder;
        into.push_back(std::move(r));
        if (unfolded) {
            list(f, folder, depth + 1, into);
        }
    }
    for (const DocumentItem& item: listing.items) {
        if (!library->shown(item)) {
            continue;
        }
        Row r;
        r.name = QString::fromStdString(item.main().filename().string());
        r.path = qstr(item.main());
        r.folder = relative;
        r.depth = depth;
        r.kind = QString::fromLatin1(item.kindName());
        if (!item.other.empty()) {
            r.icon = LibraryModel::fileIconOf(item.other);
        }
        into.push_back(std::move(r));
    }
}

void LibraryTreeModel::refresh() {
    if (!isActive) {
        stale = true;
        return;
    }
    stale = false;
    std::vector<Row> next;
    if (library && library->available()) {
        list(library->library()->root(), {}, 0, next);
    }
    setRows(std::move(next));
}

void LibraryTreeModel::setRows(std::vector<Row> next) {
    // What stays at the top and at the bottom keeps its place: only the rows between them come and go. (A folder folded
    // or unfolded is one such block; the view does not jump.)
    auto same = [](const Row& a, const Row& b) { return a.path == b.path && a.depth == b.depth; };
    const size_t before = rows.size();
    size_t top = 0;
    while (top < rows.size() && top < next.size() && same(rows[top], next[top])) {
        ++top;
    }
    size_t bottom = 0;
    while (bottom < rows.size() - top && bottom < next.size() - top &&
           same(rows[rows.size() - 1 - bottom], next[next.size() - 1 - bottom])) {
        ++bottom;
    }
    // (the row numbers move below: the mark is taken away first, and set again at the end)
    if (current >= 0) {
        const QModelIndex was = index(std::exchange(current, -1));
        Q_EMIT dataChanged(was, was, {CurrentRole});
    }
    using Diff = std::vector<Row>::difference_type;
    const auto at = static_cast<Diff>(top);
    if (const size_t gone = rows.size() - top - bottom; gone > 0) {
        beginRemoveRows({}, static_cast<int>(top), static_cast<int>(top + gone) - 1);
        rows.erase(rows.begin() + at, rows.begin() + at + static_cast<Diff>(gone));
        endRemoveRows();
    }
    if (const size_t added = next.size() - top - bottom; added > 0) {
        beginInsertRows({}, static_cast<int>(top), static_cast<int>(top + added) - 1);
        rows.insert(rows.begin() + at, next.begin() + at, next.begin() + at + static_cast<Diff>(added));
        endInsertRows();
    }
    // (the rows that stayed: folded or unfolded, no longer empty, ...)
    for (size_t i = 0; i < rows.size(); ++i) {
        if (!(rows[i] == next[i])) {
            rows[i] = std::move(next[i]);
            const QModelIndex m = index(static_cast<int>(i));
            Q_EMIT dataChanged(m, m);
        }
    }
    if (rows.size() != before) {
        Q_EMIT countChanged();
    }
    current = findCurrent();
    if (current >= 0) {
        Q_EMIT dataChanged(index(current), index(current), {CurrentRole});
    }
    Q_EMIT currentRowChanged();
}

int LibraryTreeModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : count(); }

QVariant LibraryTreeModel::data(const QModelIndex& i, int role) const {
    if (!i.isValid() || i.row() >= count()) {
        return {};
    }
    const Row& r = rows[static_cast<size_t>(i.row())];
    switch (role) {
        case NameRole:
            return r.name;
        case PathRole:
            return r.path;
        case FolderRole:
            return r.folder;
        case DepthRole:
            return r.depth;
        case IsFolderRole:
            return r.isFolder;
        case ExpandedRole:
            return r.expanded;
        case HasChildrenRole:
            return r.hasChildren;
        case CurrentRole:
            return i.row() == current;
        case KindRole:
            return r.kind;
        case FileIconRole:
            return r.icon;
        default:
            return {};
    }
}

QHash<int, QByteArray> LibraryTreeModel::roleNames() const {
    return {{NameRole, "name"},       {PathRole, "path"},         {FolderRole, "folder"},
            {DepthRole, "depth"},     {IsFolderRole, "isFolder"}, {ExpandedRole, "expanded"},
            {HasChildrenRole, "hasChildren"}, {CurrentRole, "current"}, {KindRole, "kind"},
            {FileIconRole, "fileIcon"}};
}

}  // namespace xqt
