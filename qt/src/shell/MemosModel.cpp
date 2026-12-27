#include "MemosModel.h"

#include <algorithm>

#include <QFileInfo>

#include "audio/OggVorbis.h"
#include "session/TextFile.h"

#include "DocumentFiles.h"
#include "Library.h"
#include "LibraryModel.h"

namespace xqt {

namespace {
constexpr const char* EXTENSION = ".ogg";
const QString NAME_FORMAT = QStringLiteral("yyyy-MM-dd HH.mm");

fs::path toPath(const QString& s) { return fs::path(s.toStdString()); }
QString qstr(const fs::path& p) { return QString::fromStdString(p.string()); }
bool within(const fs::path& dir, const fs::path& parent) {
    const fs::path rel = dir.lexically_relative(parent);
    return !rel.empty() && *rel.begin() != "..";
}
}  // namespace

bool MemosModel::Row::operator==(const Row& o) const {
    return folder == o.folder && file == o.file && name == o.name && when == o.when && durationMs == o.durationMs &&
           note == o.note && std::equal(links.begin(), links.end(), o.links.begin(), o.links.end(), [](const auto& a, const auto& b) {
               return a.title == b.title && a.target == b.target;
           });
}

MemosModel::MemosModel(LibraryModel* library, TodoListsModel::Files files, QObject* parent):
        QAbstractListModel(parent), library(library), access(std::move(files)) {
    poll.setInterval(1000);
    connect(&poll, &QTimer::timeout, this, &MemosModel::refresh);
    const auto again = [this] {
        if (isActive) {
            refresh();
        }
    };
    connect(library, &LibraryModel::libraryChanged, this, again);
    connect(library, &LibraryModel::filesChanged, this, again);
    connect(library, &LibraryModel::folderChanged, this, again);
}

int MemosModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : static_cast<int>(rows.size()); }

QVariant MemosModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= rowCount()) {
        return {};
    }
    const Row& r = rows[static_cast<size_t>(index.row())];
    switch (role) {
        case KindRole:
            return r.folder ? QStringLiteral("folder") : QStringLiteral("memo");
        case PathRole:
            return qstr(r.file);
        case NameRole:
            return r.name;
        case WhenRole:
            return r.when;
        case DurationRole:
            return r.durationMs;
        case NoteRole:
            return r.note;
        case LinksRole: {
            QVariantList out;
            for (const auto& l: r.links) {
                out << QVariantMap{{"title", l.title}, {"target", l.target}};
            }
            return out;
        }
        case NotePathRole:
            return qstr(noteOf(r.file));
        default:
            return {};
    }
}

QHash<int, QByteArray> MemosModel::roleNames() const {
    return {{KindRole, "kind"},         {PathRole, "path"}, {NameRole, "name"},   {WhenRole, "when"},
            {DurationRole, "duration"}, {NoteRole, "note"}, {LinksRole, "links"}, {NotePathRole, "notePath"}};
}

void MemosModel::setActive(bool on) {
    if (on == isActive) {
        return;
    }
    isActive = on;
    Q_EMIT activeChanged();
    if (on) {
        poll.start();
        refresh();
    } else {
        poll.stop();
        known.clear();
    }
}

void MemosModel::setFolderOnly(bool on) {
    if (on != onlyFolder) {
        onlyFolder = on;
        Q_EMIT folderOnlyChanged();
        if (isActive) {
            refresh();
        }
    }
}

void MemosModel::setRecordingFile(const QString& path) {
    if (path != recording) {
        recording = path;
        Q_EMIT recordingFileChanged();
        if (isActive) {
            refresh();
        }
    }
}

fs::path MemosModel::scope() const {
    fs::path dir = library->library()->root();
    if (!library->folder().isEmpty()) {
        dir /= toPath(library->folder());
        // (the memos' own folder is shown, or that of the to-dos)
        if (dir.filename() == FOLDER || dir.filename() == todolists::FOLDER) {
            dir = dir.parent_path();
        }
    }
    return dir;
}

QString MemosModel::newFile(bool root) const {
    if (!library || !library->library()) {
        return {};
    }
    return qstr(newFileIn(root ? library->library()->root() : scope(), QDateTime::currentDateTime()));
}

fs::path MemosModel::newFileIn(const fs::path& folder, const QDateTime& when) {
    const std::string name = when.toString(NAME_FORMAT).toStdString();
    std::error_code ec;
    for (int n = 1;; ++n) {
        fs::path file = folder / FOLDER / (name + (n > 1 ? " (" + std::to_string(n) + ")" : std::string()) + EXTENSION);
        if (!fs::exists(file, ec) && !fs::exists(noteOf(file), ec)) {
            return file;
        }
    }
}

fs::path MemosModel::noteOf(const fs::path& memo) { return fs::path(memo).replace_extension(".md"); }

qint64 MemosModel::lengthOf(const fs::path& memo) {
    const auto stamp = fileio::fileStamp(memo);
    if (!stamp) {
        return -1;
    }
    if (const auto it = known.find(memo); it != known.end() && it->second.stamp == *stamp) {
        return it->second.durationMs;
    }
    return (known[memo] = Known{*stamp, audio::durationMsOf(memo), {}}).durationMs;
}

std::string MemosModel::noteText(const fs::path& note) {
    if (access.openText) {
        if (auto text = access.openText(note)) {
            known.erase(note);
            return *text;
        }
    }
    const auto stamp = fileio::fileStamp(note);
    if (!stamp) {
        known.erase(note);
        return {};
    }
    if (const auto it = known.find(note); it != known.end() && it->second.stamp == *stamp) {
        return it->second.text;
    }
    TextFile t;
    std::string error;
    const bool ok = t.load(note, TextFile::Kind::Markdown, error) && t.editable();
    return (known[note] = Known{*stamp, 0, ok ? t.text() : std::string()}).text;
}

void MemosModel::refresh() {
    std::vector<Row> next;
    int found = 0;
    if (library && library->library()) {
        const fs::path root = library->library()->root();
        const fs::path in = onlyFolder ? scope() : root;
        std::vector<fs::path> folders;
        for (const fs::path& dir: library->foldersNamed(FOLDER)) {
            if (within(dir, in)) {
                folders.push_back(dir);
            }
        }
        // (one made a moment ago, by the first memo)
        std::error_code ec;
        if (const fs::path own = in / FOLDER;
            std::find(folders.begin(), folders.end(), own) == folders.end() && fs::is_directory(own, ec)) {
            folders.push_back(own);
        }
        const auto nameOf = [&](const fs::path& dir) {
            return QString::fromStdString(library->library()->relative(dir.parent_path()));
        };
        std::sort(folders.begin(), folders.end(),
                  [&](const auto& a, const auto& b) { return DocumentFiles::namesLess(nameOf(a), nameOf(b)); });
        std::vector<std::vector<Row>> groups;
        for (const fs::path& dir: folders) {
            std::vector<Row> group;
            for (const auto& entry: fs::directory_iterator(dir, fs::directory_options::skip_permission_denied, ec)) {
                const fs::path& file = entry.path();
                if (file.extension() != EXTENSION || file.filename().string().front() == '.' || qstr(file) == recording ||
                    !entry.is_regular_file(ec)) {
                    continue;
                }
                Row r;
                r.file = file;
                r.name = qstr(file.stem());
                r.when = QDateTime::fromString(r.name.left(NAME_FORMAT.size()), NAME_FORMAT);
                if (!r.when.isValid()) {
                    r.when = QFileInfo(qstr(file)).lastModified();
                }
                r.durationMs = lengthOf(file);
                const QString text = QString::fromStdString(noteText(noteOf(file))).trimmed();
                r.note = todolists::bodyOf(text);
                r.links = todolists::linksOf(text);
                group.push_back(std::move(r));
            }
            std::sort(group.begin(), group.end(),
                      [](const Row& a, const Row& b) { return a.when != b.when ? a.when > b.when : a.name > b.name; });
            if (!group.empty()) {
                groups.push_back(std::move(group));
            }
        }
        for (auto& group: groups) {
            if (groups.size() > 1) {
                const QString folder = nameOf(group.front().file.parent_path());
                next.push_back({true, group.front().file.parent_path(), folder.isEmpty() ? library->name() : folder, {}, 0, {}, {}});
            }
            found += static_cast<int>(group.size());
            std::move(group.begin(), group.end(), std::back_inserter(next));
        }
    }
    if (next != rows) {
        // What is the same at the beginning and the end stays (a row being written in keeps its text)
        const auto same = [](const Row& a, const Row& b) { return a.folder == b.folder && a.file == b.file; };
        if (next.size() == rows.size() && std::equal(rows.begin(), rows.end(), next.begin(), same)) {
            for (size_t i = 0; i < rows.size(); ++i) {
                if (!(rows[i] == next[i])) {
                    rows[i] = std::move(next[i]);
                    Q_EMIT dataChanged(index(static_cast<int>(i)), index(static_cast<int>(i)));
                }
            }
        } else {
            beginResetModel();
            rows = std::move(next);
            endResetModel();
        }
    }
    if (found != memos) {
        memos = found;
        Q_EMIT countChanged();
    }
}

const MemosModel::Row* MemosModel::at(int row) const {
    return row >= 0 && row < rowCount() && !rows[static_cast<size_t>(row)].folder ? &rows[static_cast<size_t>(row)] : nullptr;
}

int MemosModel::rowOf(const QString& path) const {
    const auto it = std::find_if(rows.begin(), rows.end(), [&](const Row& r) { return !r.folder && qstr(r.file) == path; });
    return it == rows.end() ? -1 : static_cast<int>(it - rows.begin());
}

bool MemosModel::rename(int row, const QString& name) {
    const Row* r = at(row);
    const QString to = name.trimmed();
    if (!r || to.isEmpty() || to == r->name) {
        return false;
    }
    const fs::path memo = r->file;
    const fs::path note = noteOf(memo);
    std::error_code ec;
    const bool noted = fs::exists(note, ec);
    // (the text first: a name that is taken there is found before the memo has another one. A Markdown file is a document:
    // its name is given without the extension)
    if (noted && !library->renamePath(qstr(note), to)) {
        return false;
    }
    const bool ok = library->renamePath(qstr(memo), to + QLatin1String(EXTENSION));
    if (!ok && noted) {
        library->renamePath(qstr(memo.parent_path() / (to.toStdString() + ".md")), qstr(note.stem()));
    }
    refresh();
    return ok;
}

bool MemosModel::changeNote(const Row& row, const std::function<QString(const QString&)>& change) {
    const bool ok = access.change && access.change(noteOf(row.file), [&](const std::string& s) -> std::optional<std::string> {
        const QString before = QString::fromStdString(s).trimmed();
        const QString after = change(before).trimmed();
        return after == before ? std::nullopt : std::optional((after.isEmpty() ? after : after + u'\n').toStdString());
    });
    refresh();
    return ok;
}

bool MemosModel::setNote(int row, const QString& text) {
    const Row* r = at(row);
    return r && changeNote(*r, [&](const QString& s) {
               // (several lines, written elsewhere: they are edited as a document)
               return s.contains(u'\n') ? s : todolists::withBody(s, text.trimmed());
           });
}

bool MemosModel::link(int row, const QString& path) {
    const Row* r = at(row);
    return r && changeNote(*r, [&](const QString& s) {
               return todolists::withLink(s, todolists::linkTo(toPath(path), noteOf(r->file)));
           });
}

bool MemosModel::unlink(int row, const QString& target) {
    const Row* r = at(row);
    return r && changeNote(*r, [&](const QString& s) {
               QStringList lines = s.split(u'\n');
               for (QString& line: lines) {
                   line = todolists::withoutLink(line, target);
               }
               return lines.join(u'\n');
           });
}

bool MemosModel::remove(int row) {
    const Row* r = at(row);
    if (!r) {
        return false;
    }
    QStringList files{qstr(r->file)};
    std::error_code ec;
    if (const fs::path note = noteOf(r->file); fs::exists(note, ec)) {
        files << qstr(note);
    }
    const bool ok = library->trashPaths(files);
    refresh();
    return ok;
}

}  // namespace xqt
