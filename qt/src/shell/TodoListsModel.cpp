#include "TodoListsModel.h"

#include <algorithm>

#include "session/DocumentLink.h"
#include "session/TextFile.h"

#include "DocumentFiles.h"
#include "DocumentLinks.h"
#include "LibraryModel.h"
#include "LibraryTodos.h"
#include "MdTasks.h"

namespace xqt {

namespace {
fs::path toPath(const QString& s) { return fs::path(s.toStdString()); }
QString qstr(const fs::path& p) { return QString::fromStdString(p.string()); }

/// `file` is in `dir` or a folder of it
bool within(const fs::path& file, const fs::path& dir) {
    const fs::path rel = file.lexically_relative(dir);
    return !rel.empty() && *rel.begin() != "..";
}
}  // namespace

bool TodoListsModel::Row::sameAs(const Row& o) const {
    return kind == o.kind && file == o.file && list == o.list &&
           (kind != Todo || (task.text == o.task.text && task.occurrence == o.task.occurrence));
}

bool TodoListsModel::Row::operator==(const Row& o) const {
    return sameAs(o) && text == o.text && task.done == o.task.done && task.depth == o.task.depth &&
           dueState == o.dueState && empty == o.empty && links == o.links;
}

TodoListsModel::TodoListsModel(LibraryModel* library, const LibraryTodosModel* page, Files files, QObject* parent):
        QAbstractListModel(parent), library(library), page(page), access(std::move(files)) {
    poll.setInterval(1000);
    connect(&poll, &QTimer::timeout, this, &TodoListsModel::refresh);
    const auto again = [this] {
        if (isActive) {
            refresh();
        }
    };
    if (library) {
        connect(library, &LibraryModel::libraryChanged, this, again);
        connect(library, &LibraryModel::filesChanged, this, again);
        connect(library, &LibraryModel::folderChanged, this, again);
    }
    if (page) {
        connect(page, &LibraryTodosModel::filtersChanged, this, [this, again] {
            ticked.clear();
            again();
        });
    }
}

void TodoListsModel::setActive(bool on) {
    if (on == isActive) {
        return;
    }
    isActive = on;
    ticked.clear();
    Q_EMIT activeChanged();
    if (on) {
        poll.start();
        refresh();
    } else {
        poll.stop();
        texts.clear();  // (read again when it is shown)
    }
}

void TodoListsModel::setLinkedTo(const QString& path) {
    if (path == document) {
        return;
    }
    document = path;
    ticked.clear();
    Q_EMIT linkedToChanged();
    if (isActive) {
        refresh();
    }
}

void TodoListsModel::setShowDone(bool on) {
    if (on != withDone) {
        withDone = on;
        ticked.clear();
        Q_EMIT countChanged();
        if (isActive) {
            refresh();
        }
    }
}

fs::path TodoListsModel::fileFor(const fs::path& doc) const {
    const fs::path root = library->library()->root();
    std::error_code ec;
    for (fs::path dir = doc.parent_path(); dir != root && within(dir, root); dir = dir.parent_path()) {
        if (const fs::path file = todolists::fileIn(dir); fs::exists(file, ec)) {
            return file;
        }
    }
    return todolists::fileIn(root);
}

std::vector<fs::path> TodoListsModel::files(fs::path& target) const {
    const fs::path root = library->library()->root();
    fs::path scope = root;
    if (!document.isEmpty()) {
        target = fileFor(toPath(document));
    } else {
        if (page && page->folderOnly() && !library->folder().isEmpty()) {
            scope = root / toPath(library->folder());
            if (scope.filename() == todolists::FOLDER) {  // (the lists' own folder is shown)
                scope = scope.parent_path();
            }
        }
        target = todolists::fileIn(scope);
    }
    std::vector<fs::path> found;
    std::error_code ec;
    for (const fs::path& dir: library->foldersNamed(todolists::FOLDER)) {
        const fs::path file = dir / todolists::FILE_NAME;
        if (file != target && within(file, scope) && fs::exists(file, ec)) {
            found.push_back(file);
        }
    }
    found.push_back(target);  // (it may not be there yet: it is made by the first to-do)
    std::sort(found.begin(), found.end(), [&](const fs::path& a, const fs::path& b) {
        return DocumentFiles::namesLess(QString::fromStdString(library->library()->relative(a.parent_path().parent_path())),
                                        QString::fromStdString(library->library()->relative(b.parent_path().parent_path())));
    });
    return found;
}

std::string TodoListsModel::textOf(const fs::path& file) {
    if (access.openText) {
        if (const auto text = access.openText(file)) {
            texts.erase(file);
            return *text;
        }
    }
    const auto stamp = fileio::fileStamp(file);
    if (!stamp) {
        texts.erase(file);
        return {};
    }
    if (const auto it = texts.find(file); it != texts.end() && it->second.stamp == *stamp) {
        return it->second.text;
    }
    TextFile t;
    std::string error;
    Read r{*stamp, t.load(file, TextFile::Kind::Markdown, error) && t.editable() ? t.text() : std::string()};
    return (texts[file] = std::move(r)).text;
}

void TodoListsModel::refresh() {
    std::vector<Row> next;
    int shown = 0, all = 0, done = 0;
    if (library && library->library()) {
        const DocumentItem item = document.isEmpty() ? DocumentItem() : DocumentFiles::itemOf(toPath(document));
        const auto leadsHere = [&](const todolists::TaskLink& l, const fs::path& from) {
            const auto link = document.isEmpty() ? std::nullopt : links::parse(l.target);
            if (!link || link->path.isEmpty()) {
                return false;
            }
            const fs::path to = links::resolvePath(from.parent_path(), link->path).lexically_normal();
            return to == toPath(document) || (item.valid() && item.has(to));
        };
        const QString state = page ? page->status() : withDone ? QStringLiteral("all") : QStringLiteral("open");
        const QString due = page ? page->due() : QStringLiteral("any");
        const QString query = page ? page->query().simplified() : QString();
        // (a new to-do is written where every open one is shown)
        const bool writing = state != QLatin1String("done") && due == QLatin1String("any") && query.isEmpty();
        const QDate today = page ? page->today() : QDate::currentDate();
        fs::path target;
        const std::vector<fs::path> from = files(target);
        for (const fs::path& file: from) {
            std::vector<Row> in;
            const auto lists = todolists::read(textOf(file));
            for (size_t l = 0; l < lists.size(); ++l) {
                const todolists::List& list = lists[l];
                std::vector<Row> tasks;
                for (const todolists::Task& t: list.tasks) {
                    if (t.text.isEmpty()) {
                        continue;
                    }
                    Row r{Row::Todo, file, static_cast<int>(l), todolists::shownText(t.text), t,
                          QString::fromStdString(md::tasks::dueDate(t.text.toStdString())), {}, {}};
                    bool here = document.isEmpty();
                    for (const todolists::TaskLink& k: todolists::linksOf(t.text)) {
                        r.links.push_back({k.title, k.target, leadsHere(k, file)});
                        here = here || r.links.back().here;
                    }
                    if (!here) {
                        continue;
                    }
                    if (r.text.isEmpty() && !r.links.empty()) {
                        r.text = r.links.front().title;
                    }
                    ++all;
                    done += t.done ? 1 : 0;
                    r.dueState = LibraryTodosModel::dueState(r.due, today);
                    const bool now = ticked.count({file, t.text}) > 0;
                    if (!now && ((state == QLatin1String("open") && t.done) || (state == QLatin1String("done") && !t.done))) {
                        continue;
                    }
                    if (!LibraryTodosModel::dueShown(due, r.due, r.dueState, t.done) ||
                        (!query.isEmpty() && !r.text.contains(query, Qt::CaseInsensitive) &&
                         !list.name.contains(query, Qt::CaseInsensitive) &&
                         std::none_of(r.links.begin(), r.links.end(), [&](const auto& k) {
                             return k.title.contains(query, Qt::CaseInsensitive);
                         }))) {
                        continue;
                    }
                    tasks.push_back(std::move(r));
                }
                const int number = static_cast<int>(l);
                const bool rowForNew = writing && document.isEmpty() && (l > 0 || lists.size() == 1 || !tasks.empty());
                if (l > 0 && (!tasks.empty() || rowForNew)) {
                    in.push_back({Row::List, file, number, list.name, {}, {}, {}, {}, list.tasks.empty()});
                }
                shown += static_cast<int>(tasks.size());
                std::move(tasks.begin(), tasks.end(), std::back_inserter(in));
                if (rowForNew) {
                    in.push_back({Row::Add, file, number, {}, {}, {}, {}, {}});
                }
            }
            if (writing && document.isEmpty()) {
                in.push_back({Row::AddList, file, 0, {}, {}, {}, {}, {}});
            }
            if (!in.empty() && from.size() > 1) {
                const QString folder = QString::fromStdString(library->library()->relative(file.parent_path().parent_path()));
                next.push_back({Row::File, file, 0, folder.isEmpty() ? library->name() : folder, {}, {}, {}, {}});
            }
            std::move(in.begin(), in.end(), std::back_inserter(next));
        }
        if (!document.isEmpty()) {
            // (one file only: no need to say which)
            const auto isFile = [](const Row& r) { return r.kind == Row::File; };
            if (std::count_if(next.begin(), next.end(), isFile) == 1) {
                std::erase_if(next, isFile);
            }
            next.push_back({Row::Add, target, 0, {}, {}, {}, {}, {}});
        }
    }
    setRows(std::move(next));
    if (shown != listedCount || all != totalCount || done != doneOnes) {
        listedCount = shown;
        totalCount = all;
        doneOnes = done;
        Q_EMIT countChanged();
    }
}

void TodoListsModel::setRows(std::vector<Row> next) {
    // What is the same at the beginning and at the end stays (a row that is written in keeps its text and the keys)
    size_t head = 0;
    while (head < rows.size() && head < next.size() && rows[head].sameAs(next[head])) {
        ++head;
    }
    size_t tail = 0;
    while (tail < rows.size() - head && tail < next.size() - head &&
           rows[rows.size() - 1 - tail].sameAs(next[next.size() - 1 - tail])) {
        ++tail;
    }
    const size_t oldEnd = rows.size() - tail;
    if (head < oldEnd) {
        beginRemoveRows({}, static_cast<int>(head), static_cast<int>(oldEnd) - 1);
        rows.erase(rows.begin() + static_cast<std::ptrdiff_t>(head), rows.begin() + static_cast<std::ptrdiff_t>(oldEnd));
        endRemoveRows();
    }
    const size_t newEnd = next.size() - tail;
    if (head < newEnd) {
        beginInsertRows({}, static_cast<int>(head), static_cast<int>(newEnd) - 1);
        rows.insert(rows.begin() + static_cast<std::ptrdiff_t>(head), next.begin() + static_cast<std::ptrdiff_t>(head),
                    next.begin() + static_cast<std::ptrdiff_t>(newEnd));
        endInsertRows();
    }
    for (size_t i = 0; i < rows.size(); ++i) {
        const bool other = !(rows[i] == next[i]);
        rows[i] = std::move(next[i]);  // (also where only its place in the file changed)
        if (other) {
            Q_EMIT dataChanged(index(static_cast<int>(i)), index(static_cast<int>(i)));
        }
    }
}

// --- writing ---

const TodoListsModel::Row* TodoListsModel::at(int row, Row::Kind kind) const {
    return row >= 0 && row < rowCount() && rows[static_cast<size_t>(row)].kind == kind ? &rows[static_cast<size_t>(row)]
                                                                                      : nullptr;
}

bool TodoListsModel::change(const fs::path& file, const todolists::Change& what) {
    const bool ok = access.change && access.change(file, what);
    refresh();
    if (ok) {
        Q_EMIT changed();
    }
    return ok;
}

QVariantMap TodoListsModel::keyOf(int row) const {
    const Row* r = at(row, Row::Todo);
    return r ? QVariantMap{{"path", qstr(r->file)}, {"text", r->task.text}, {"occurrence", r->task.occurrence}} : QVariantMap();
}

int TodoListsModel::rowOf(const QVariantMap& key) const {
    const auto it = std::find_if(rows.begin(), rows.end(), [&](const Row& r) {
        return r.kind == Row::Todo && r.task.text == key["text"].toString() &&
               r.task.occurrence == key["occurrence"].toInt() && qstr(r.file) == key["path"].toString();
    });
    return it == rows.end() ? -1 : static_cast<int>(it - rows.begin());
}

int TodoListsModel::firstAddRow() const {
    const auto it = std::find_if(rows.begin(), rows.end(), [](const Row& r) { return r.kind == Row::Add; });
    return it == rows.end() ? -1 : static_cast<int>(it - rows.begin());
}

bool TodoListsModel::add(int row, const QString& text) {
    const Row* r = at(row, Row::Add);
    if (!r || text.trimmed().isEmpty()) {
        return false;
    }
    const QString task = document.isEmpty() ? text : todolists::withLink(text, todolists::linkTo(toPath(document), r->file));
    return change(r->file, [task, list = r->list](const std::string& s) { return todolists::withTask(s, list, task); });
}

bool TodoListsModel::addList(int row, const QString& name) {
    const Row* r = at(row, Row::AddList);
    return r && change(r->file, [name](const std::string& s) { return todolists::withList(s, name); });
}

bool TodoListsModel::renameList(int row, const QString& name) {
    const Row* r = at(row, Row::List);
    return r && change(r->file, [name, l = r->list](const std::string& s) { return todolists::withListName(s, l, name); });
}

bool TodoListsModel::removeList(int row) {
    const Row* r = at(row, Row::List);
    return r && change(r->file, [l = r->list](const std::string& s) { return todolists::withoutList(s, l); });
}

bool TodoListsModel::setDone(int row, bool done) {
    const Row* r = at(row, Row::Todo);
    if (!r) {
        return false;
    }
    ticked.insert({r->file, r->task.text});
    const todolists::Id id{r->task.text, r->task.occurrence};
    return change(r->file, [id, done](const std::string& s) { return todolists::withDone(s, id, done); });
}

bool TodoListsModel::setText(int row, const QString& text) {
    const Row* r = at(row, Row::Todo);
    if (!r || text.trimmed().isEmpty()) {
        return false;
    }
    const todolists::Id id{r->task.text, r->task.occurrence};
    const QString now = todolists::withBody(r->task.text, text);
    return change(r->file, [id, now](const std::string& s) { return todolists::withText(s, id, now); });
}

bool TodoListsModel::remove(int row) {
    const Row* r = at(row, Row::Todo);
    if (!r) {
        return false;
    }
    const todolists::Id id{r->task.text, r->task.occurrence};
    return change(r->file, [id](const std::string& s) { return todolists::withoutTask(s, id); });
}

std::optional<TodoListsModel::Goal> TodoListsModel::after(const Row& row) const {
    // (from the file, not from the rows: the next one may be hidden by a filter)
    std::string text;
    if (const auto open = access.openText ? access.openText(row.file) : std::nullopt) {
        text = *open;
    } else if (const auto it = texts.find(row.file); it != texts.end()) {
        text = it->second.text;
    }
    const auto lists = todolists::read(text);
    if (static_cast<size_t>(row.list) >= lists.size()) {
        return std::nullopt;
    }
    const auto& tasks = lists[static_cast<size_t>(row.list)].tasks;
    auto t = std::find_if(tasks.begin(), tasks.end(), [&](const auto& k) {
        return k.text == row.task.text && k.occurrence == row.task.occurrence;
    });
    if (t == tasks.end()) {
        return std::nullopt;
    }
    t = std::find_if(t + 1, tasks.end(), [](const auto& k) { return k.depth == 0; });
    return t == tasks.end() ? Goal{row.list, std::nullopt} : Goal{row.list, todolists::Id{t->text, t->occurrence}};
}

std::optional<TodoListsModel::Goal> TodoListsModel::goalOf(int from, int to) const {
    const Row* r = at(from, Row::Todo);
    if (!r || to < 0 || to > rowCount()) {
        return std::nullopt;
    }
    if (to < rowCount()) {
        const Row& t = rows[static_cast<size_t>(to)];
        if (t.file == r->file && t.kind == Row::Todo) {
            return Goal{t.list, todolists::Id{t.task.text, t.task.occurrence}};
        }
        if (t.file == r->file && t.kind == Row::Add && document.isEmpty()) {
            return Goal{t.list, std::nullopt};
        }
    }
    if (const Row* above = at(to - 1, Row::Todo); above && above->file == r->file) {
        return after(*above);
    }
    return std::nullopt;
}

bool TodoListsModel::canMoveTo(int from, int to) const { return goalOf(from, to).has_value(); }

bool TodoListsModel::moveTo(int from, int to) {
    const auto goal = goalOf(from, to);
    if (!goal) {
        return false;
    }
    const Row& r = rows[static_cast<size_t>(from)];
    const todolists::Id id{r.task.text, r.task.occurrence};
    return change(r.file, [id, goal](const std::string& s) { return todolists::withTaskAt(s, id, goal->list, goal->before); });
}

bool TodoListsModel::moveBy(int row, int step) {
    const Row* r = at(row, Row::Todo);
    if (!r || step == 0) {
        return false;
    }
    int to = row + (step < 0 ? -1 : 1);
    // (what is indented below a to-do moves with it)
    while (const Row* t = at(to, Row::Todo)) {
        if (t->task.depth == 0) {
            break;
        }
        to += step < 0 ? -1 : 1;
    }
    if (step < 0) {
        if (at(to, Row::List)) {
            --to;  // (the row for a new one of the list above: its end)
        }
        return at(to, Row::Add) || at(to, Row::Todo) ? moveTo(row, to) : false;
    }
    if (const Row* t = at(to, Row::Todo); t && t->file == r->file && t->list == r->list) {
        const auto goal = after(*t);
        const todolists::Id id{r->task.text, r->task.occurrence};
        return goal && change(r->file, [id, goal](const std::string& s) {
                   return todolists::withTaskAt(s, id, goal->list, goal->before);
               });
    }
    // Past the end of its list: the first of the next one
    for (; to < rowCount() && rows[static_cast<size_t>(to)].file == r->file; ++to) {
        const Row& t = rows[static_cast<size_t>(to)];
        if (t.list > r->list && (t.kind == Row::Todo || t.kind == Row::Add)) {
            return moveTo(row, to);
        }
    }
    return false;
}

bool TodoListsModel::moveToList(int row, int list) {
    const Row* r = at(row, Row::Todo);
    if (!r) {
        return false;
    }
    const todolists::Id id{r->task.text, r->task.occurrence};
    return change(r->file, [id, list](const std::string& s) { return todolists::withTaskAt(s, id, list, std::nullopt); });
}

QVariantList TodoListsModel::listsOf(int row) const {
    QVariantList out;
    if (row < 0 || row >= rowCount()) {
        return out;
    }
    for (const Row& r: rows) {
        if (r.file == rows[static_cast<size_t>(row)].file && r.kind == Row::List) {
            out.append(QVariantMap{{"list", r.list}, {"name", r.text}});
        }
    }
    return out;
}

bool TodoListsModel::link(int row, const QString& path) {
    const Row* r = at(row, Row::Todo);
    if (!r || path.isEmpty()) {
        return false;
    }
    const todolists::Id id{r->task.text, r->task.occurrence};
    const QString now = todolists::withLink(r->task.text, todolists::linkTo(toPath(path), r->file));
    return change(r->file, [id, now](const std::string& s) { return todolists::withText(s, id, now); });
}

bool TodoListsModel::unlink(int row, const QString& target) {
    const Row* r = at(row, Row::Todo);
    if (!r) {
        return false;
    }
    const todolists::Id id{r->task.text, r->task.occurrence};
    const QString now = todolists::withoutLink(r->task.text, target);
    return change(r->file, [id, now](const std::string& s) { return todolists::withText(s, id, now); });
}

// --- the rows ---

QVariantMap TodoListsModel::get(int row) const {
    const Row* r = at(row, Row::Todo);
    if (!r) {
        return {};
    }
    QString name = tr("To-dos");
    for (int i = row; i >= 0; --i) {
        if (const Row* l = at(i, Row::List); l && l->file == r->file && l->list == r->list) {
            name = l->text;
            break;
        }
    }
    return {{"text", r->text},          {"rawText", r->task.text}, {"occurrence", r->task.occurrence},
            {"due", r->due},            {"done", r->task.done},    {"name", name},
            {"path", qstr(r->file)},    {"page", -1}};
}

QVariantList TodoListsModel::listed() const {
    QVariantList out;
    for (int i = 0; i < rowCount(); ++i) {
        if (at(i, Row::Todo)) {
            out.append(get(i));
        }
    }
    return out;
}

int TodoListsModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(rows.size());
}

QVariant TodoListsModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= rowCount()) {
        return {};
    }
    const Row& r = rows[static_cast<size_t>(index.row())];
    switch (role) {
        case KindRole: {
            static const char* const kinds[] = {"file", "list", "todo", "add", "addList"};
            return QString::fromLatin1(kinds[r.kind]);
        }
        case PathRole:
            return qstr(r.file);
        case TextRole:
            return r.text;
        case EditTextRole:
            return r.kind == Row::Todo ? todolists::bodyOf(r.task.text) : r.text;
        case RawTextRole:
            return r.task.text;
        case DoneRole:
            return r.task.done;
        case DueRole:
            return r.due;
        case DueStateRole:
            return r.dueState;
        case LinksRole: {
            QVariantList out;
            for (const auto& l: r.links) {
                out.append(QVariantMap{{"title", l.title}, {"target", l.target}, {"here", l.here}});
            }
            return out;
        }
        case DepthRole:
            return r.task.depth;
        case ListRole:
            return r.list;
        case EmptyRole:
            return r.empty;
        default:
            return {};
    }
}

QHash<int, QByteArray> TodoListsModel::roleNames() const {
    return {{KindRole, "kind"},       {PathRole, "path"}, {TextRole, "text"},         {EditTextRole, "editText"},
            {RawTextRole, "rawText"}, {DoneRole, "done"}, {DueRole, "due"},           {DueStateRole, "dueState"},
            {LinksRole, "links"},     {DepthRole, "depth"}, {ListRole, "list"}, {EmptyRole, "empty"}};
}

}  // namespace xqt
