#include "TodoLists.h"

#include <algorithm>
#include <map>

#include <QCoreApplication>
#include <QRegularExpression>

#include "session/DocumentLink.h"
#include "session/FileIo.h"
#include "session/TextFile.h"

#include "DocumentFiles.h"
#include "DocumentLinks.h"
#include "MdTasks.h"

namespace xqt::todolists {

namespace {
QString tr(const char* text) { return QCoreApplication::translate("Todos", text); }
QString qstr(std::string_view s) { return QString::fromUtf8(s.data(), static_cast<qsizetype>(s.size())); }

/// One line for a file: no line breaks in it
QString oneLine(const QString& s) { return s.simplified(); }

size_t lineEnd(std::string_view s, size_t at) {
    const size_t nl = s.find('\n', at);
    return nl == std::string_view::npos ? s.size() : nl;
}
/// The columns a line is indented by (npos: an empty line)
size_t indentOf(std::string_view line) {
    size_t n = 0;
    for (const char c: line) {
        if (c == ' ') {
            ++n;
        } else if (c == '\t') {
            n += 4 - n % 4;
        } else if (c != '\r') {
            return n;
        }
    }
    return std::string_view::npos;
}

/// Where the lines indented below the line [begin, …) end (after their last line break)
size_t blockEnd(std::string_view s, size_t begin) {
    const size_t indent = indentOf(s.substr(begin, lineEnd(s, begin) - begin));
    size_t end = std::min(s.size(), lineEnd(s, begin) + 1);
    for (size_t at = end; at < s.size();) {
        const size_t e = lineEnd(s, at);
        const size_t in = indentOf(s.substr(at, e - at));
        if (in != std::string_view::npos) {  // (an empty line belongs to it when more comes below)
            if (in <= indent) {
                break;
            }
            end = std::min(s.size(), e + 1);
        }
        at = e + 1;
    }
    return end;
}

/// The "##" headings: the start of each one's line, its end and its name
struct Heading {
    size_t begin, end;
    QString name;
};
std::vector<Heading> headings(std::string_view s) {
    std::vector<Heading> out;
    std::string_view fence;
    for (size_t at = 0; at < s.size();) {
        const size_t e = lineEnd(s, at);
        std::string_view line = s.substr(at, e - at);
        const size_t indent = indentOf(line);
        if (indent < 4) {
            const std::string_view text = line.substr(std::min(line.find_first_not_of(" \t"), line.size()));
            if (!fence.empty()) {
                if (text.starts_with(fence)) {
                    fence = {};
                }
            } else if (text.starts_with("```") || text.starts_with("~~~")) {
                fence = text.substr(0, 3);
            } else if (text == "##" || text.starts_with("## ")) {
                QString name = qstr(text.substr(2)).trimmed();
                static const QRegularExpression closing(QStringLiteral("(^|\\s)#+$"));
                name.remove(closing);
                out.push_back({at, std::min(s.size(), e + 1), name.trimmed()});
            }
        }
        at = e + 1;
    }
    return out;
}

/// Where the task is: its list and its place in it
struct Found {
    size_t list = 0, task = 0;
};
std::optional<Found> find(const std::vector<List>& lists, const Id& id) {
    for (size_t l = 0; l < lists.size(); ++l) {
        for (size_t t = 0; t < lists[l].tasks.size(); ++t) {
            const Task& task = lists[l].tasks[t];
            if (task.text == id.text && task.occurrence == id.occurrence) {
                return Found{l, t};
            }
        }
    }
    return std::nullopt;
}

/// `lines` (each with its line break) put in at `at`: with an empty line around them where text that is no list is next
std::string inserted(const std::string& s, size_t at, std::string lines) {
    std::string out = s.substr(0, at);
    if (!out.empty() && out.back() != '\n') {
        out += '\n';
    }
    if (!lines.empty() && lines.back() != '\n') {
        lines += '\n';
    }
    out += lines;
    out += s.substr(at);
    return out;
}

/// Where a task goes at the end of a list, and what must come before it (an empty line after a heading or a text)
size_t endOf(const std::string& s, const List& list, std::string& before) {
    before.clear();
    for (auto t = list.tasks.rbegin(); t != list.tasks.rend(); ++t) {
        if (t->depth == 0) {
            return t->end;
        }
    }
    size_t at = list.end;
    while (at > list.begin && (s[at - 1] == '\n' || s[at - 1] == ' ' || s[at - 1] == '\r')) {
        --at;
    }
    if (at > list.begin) {
        at = std::min(list.end, lineEnd(s, at) + 1);
    }
    if (at > 0) {
        before = "\n";
    }
    return at;
}

/// A line of a task: the list's own bullet
std::string taskLine(const std::string& s, const List& list, const QString& text) {
    char bullet = '-';
    if (!list.tasks.empty()) {
        const char c = s[s.find_first_not_of(" \t", list.tasks.front().begin)];
        bullet = c == '*' || c == '+' ? c : '-';
    }
    return std::string(1, bullet) + " [ ] " + oneLine(text).toStdString() + "\n";
}

/// The lines without the first one's indentation
std::string unindented(std::string_view block) {
    const size_t indent = std::min(block.find_first_not_of(" \t"), block.size());
    std::string out;
    for (size_t at = 0; at < block.size();) {
        const size_t e = std::min(block.size(), lineEnd(block, at) + 1);
        size_t from = at;
        while (from < e && from - at < indent && (block[from] == ' ' || block[from] == '\t')) {
            ++from;
        }
        out += block.substr(from, e - from);
        at = e;
    }
    return out;
}

const QRegularExpression& linkPattern() {
    static const QRegularExpression re(
            QStringLiteral(R"((?<!!)\[((?:\\.|[^\]\\])*)\]\((<[^>]*>|(?:\\.|[^()\s\\]|\([^()\s]*\))*)\))"));
    return re;
}
QString titleOf(const QRegularExpressionMatch& m) {
    static const QRegularExpression escaped(QStringLiteral(R"(\\([\\\[\]*_`]))"));
    return m.captured(1).replace(escaped, QStringLiteral("\\1"));
}
QString targetOf(const QRegularExpressionMatch& m) {
    QString t = m.captured(2);
    return t.startsWith(QLatin1Char('<')) ? t.mid(1, t.size() - 2) : t;
}
/// Where the links at the end begin (the text's length: none)
qsizetype tailOf(const QString& text) {
    qsizetype tail = text.size();
    std::vector<std::pair<qsizetype, qsizetype>> links;
    for (auto it = linkPattern().globalMatch(text); it.hasNext();) {
        const auto m = it.next();
        links.emplace_back(m.capturedStart(), m.capturedEnd());
    }
    for (auto l = links.rbegin(); l != links.rend(); ++l) {
        if (!QStringView(text).mid(l->second, tail - l->second).trimmed().isEmpty()) {
            break;
        }
        tail = l->first;
    }
    return tail;
}
}  // namespace

bool isListFile(const fs::path& file) {
    return file.filename() == FILE_NAME && file.parent_path().filename() == FOLDER;
}

std::vector<List> read(const std::string& s) {
    std::vector<List> lists;
    lists.push_back({{}, 0, s.size(), {}});
    for (const Heading& h: headings(s)) {
        lists.back().end = h.begin;
        lists.push_back({h.name, h.end, s.size(), {}});
    }
    std::map<std::string, int> seen;
    size_t at = 0;
    for (const md::tasks::Task& t: md::tasks::find(s)) {
        while (at + 1 < lists.size() && t.lineBegin >= lists[at].end) {
            ++at;
        }
        Task task;
        task.text = QString::fromStdString(t.text);
        task.occurrence = seen[t.text]++;
        task.done = t.done;
        task.begin = t.lineBegin;
        task.end = std::min(blockEnd(s, t.lineBegin), lists[at].end);
        auto& tasks = lists[at].tasks;
        for (const Task& above: tasks) {
            task.depth += above.begin < task.begin && task.begin < above.end ? 1 : 0;
        }
        tasks.push_back(std::move(task));
    }
    return lists;
}

std::optional<std::string> withTask(const std::string& s, int list, const QString& text) {
    const auto lists = read(s);
    if (list < 0 || static_cast<size_t>(list) >= lists.size() || oneLine(text).isEmpty()) {
        return std::nullopt;
    }
    const List& l = lists[static_cast<size_t>(list)];
    std::string before;
    const size_t at = endOf(s, l, before);
    const bool more = at < s.size() && s[at] != '\n' && l.tasks.empty();  // (a heading follows at once)
    return inserted(s, at, before + taskLine(s, l, text) + (more ? "\n" : ""));
}

std::optional<std::string> withList(const std::string& s, const QString& name) {
    if (oneLine(name).isEmpty()) {
        return std::nullopt;
    }
    std::string out = s;
    while (!out.empty() && (out.back() == '\n' || out.back() == ' ' || out.back() == '\r')) {
        out.pop_back();
    }
    return out + (out.empty() ? "## " : "\n\n## ") + oneLine(name).toStdString() + "\n";
}

std::optional<std::string> withListName(const std::string& s, int list, const QString& name) {
    const auto found = headings(s);
    if (list < 1 || static_cast<size_t>(list) > found.size() || oneLine(name).isEmpty()) {
        return std::nullopt;
    }
    const Heading& h = found[static_cast<size_t>(list) - 1];
    return s.substr(0, h.begin) + "## " + oneLine(name).toStdString() + "\n" + s.substr(h.end);
}

std::optional<std::string> withoutList(const std::string& s, int list) {
    const auto found = headings(s);
    const auto lists = read(s);
    if (list < 1 || static_cast<size_t>(list) > found.size() || !lists[static_cast<size_t>(list)].tasks.empty()) {
        return std::nullopt;
    }
    // (a text below the heading stays: only the heading's line and the empty lines after it go)
    const Heading& h = found[static_cast<size_t>(list) - 1];
    size_t end = h.end;
    while (end < s.size() && s[end] == '\n') {
        ++end;
    }
    return s.substr(0, h.begin) + s.substr(end);
}

std::optional<std::string> withText(const std::string& s, const Id& id, const QString& text) {
    const auto lists = read(s);
    const auto at = find(lists, id);
    if (!at || oneLine(text).isEmpty()) {
        return std::nullopt;
    }
    const Task& t = lists[at->list].tasks[at->task];
    const size_t end = lineEnd(s, t.begin);
    const size_t box = s.find(']', s.find('[', t.begin));
    if (box == std::string::npos || box >= end) {
        return std::nullopt;
    }
    return s.substr(0, box + 1) + " " + oneLine(text).toStdString() + s.substr(end);
}

std::optional<std::string> withDone(const std::string& s, const Id& id, bool done) {
    const auto lists = read(s);
    const auto at = find(lists, id);
    if (!at) {
        return std::nullopt;
    }
    return md::tasks::withTask(s, s.find('[', lists[at->list].tasks[at->task].begin) + 1, done);
}

std::optional<std::string> withoutTask(const std::string& s, const Id& id) {
    const auto lists = read(s);
    const auto at = find(lists, id);
    if (!at) {
        return std::nullopt;
    }
    const Task& t = lists[at->list].tasks[at->task];
    return s.substr(0, t.begin) + s.substr(t.end);
}

std::optional<std::string> withTaskAt(const std::string& s, const Id& id, int list, const std::optional<Id>& before) {
    const auto lists = read(s);
    const auto from = find(lists, id);
    if (!from || list < 0 || static_cast<size_t>(list) >= lists.size()) {
        return std::nullopt;
    }
    const Task& t = lists[from->list].tasks[from->task];
    std::string lines = unindented(std::string_view(s).substr(t.begin, t.end - t.begin));
    size_t to = 0;
    std::string gap;
    if (before) {
        const auto at = find(lists, *before);
        if (!at || at->list != static_cast<size_t>(list)) {
            return std::nullopt;
        }
        // (before one that is indented below another: before that other one)
        const auto& tasks = lists[at->list].tasks;
        size_t top = at->task;
        while (top > 0 && tasks[top].depth > 0) {
            --top;
        }
        to = tasks[top].begin;
    } else {
        to = endOf(s, lists[static_cast<size_t>(list)], gap);
    }
    if (to >= t.begin && to <= t.end && t.depth == 0) {
        return s;  // (it is there)
    }
    if (to > t.begin && to < t.end) {
        return std::nullopt;  // (into itself)
    }
    if (!lines.empty() && lines.back() != '\n') {
        lines += '\n';
    }
    if (to >= t.end) {
        std::string out = inserted(s, to, gap + lines + (!gap.empty() && to < s.size() && s[to] != '\n' ? "\n" : ""));
        return out.erase(t.begin, t.end - t.begin);
    }
    std::string out = s.substr(0, t.begin) + s.substr(t.end);
    return inserted(out, to, gap + lines + (!gap.empty() && to < out.size() && out[to] != '\n' ? "\n" : ""));
}

std::vector<TaskLink> linksOf(const QString& text) {
    std::vector<TaskLink> out;
    for (auto it = linkPattern().globalMatch(text); it.hasNext();) {
        const auto m = it.next();
        out.push_back({titleOf(m), targetOf(m)});
    }
    return out;
}

QString bodyOf(const QString& text) { return text.left(tailOf(text)).trimmed(); }

QString withBody(const QString& text, const QString& body) {
    return (oneLine(body) + QLatin1Char(' ') + text.mid(tailOf(text))).trimmed();
}

QString shownText(const QString& text) {
    QString body = QString::fromStdString(md::tasks::withoutDueDate(bodyOf(text).toStdString()));
    QString out;
    qsizetype at = 0;
    for (auto it = linkPattern().globalMatch(body); it.hasNext();) {
        const auto m = it.next();
        out += body.mid(at, m.capturedStart() - at) + titleOf(m);
        at = m.capturedEnd();
    }
    return (out + body.mid(at)).simplified();
}

QString withLink(const QString& text, const QString& markdownLink) {
    if (text.contains(markdownLink)) {
        return text;
    }
    return (text.trimmed() + QLatin1Char(' ') + markdownLink).trimmed();
}

QString withoutLink(const QString& text, const QString& target) {
    const qsizetype tail = tailOf(text);
    for (auto it = linkPattern().globalMatch(text); it.hasNext();) {
        const auto m = it.next();
        if (targetOf(m) == target) {
            // (in the middle of a sentence its words stay)
            return (text.left(m.capturedStart()) + (m.capturedStart() < tail ? titleOf(m) : QString()) +
                    text.mid(m.capturedEnd()))
                    .simplified();
        }
    }
    return text;
}

QString linkTo(const fs::path& doc, const fs::path& from) {
    const DocumentItem item = DocumentFiles::itemOf(doc);
    return links::markdown(QString::fromStdString(item.valid() ? item.name() : doc.stem().string()),
                           DocumentLinks::linkToFile(doc, from));
}

bool changeFile(const fs::path& file, const Change& change, std::string& error) {
    error.clear();
    std::error_code ec;
    if (!fs::exists(file, ec)) {
        const auto text = change({});
        if (!text) {
            return false;
        }
        fs::create_directories(file.parent_path(), ec);
        return TextFile::writeAtomically(file, *text, error);
    }
    const fileio::FileWriteLock lock(file);  // (another writer of the app waits)
    TextFile t;
    if (!t.load(file, TextFile::Kind::Markdown, error)) {
        return false;
    }
    if (!t.editable()) {
        error = tr("The file cannot be edited (not UTF-8, or too big).").toStdString();
        return false;
    }
    const auto text = change(t.text());
    return text && (*text == t.text() || t.save(*text, error));
}

}  // namespace xqt::todolists
