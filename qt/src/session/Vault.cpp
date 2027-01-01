#include "Vault.h"

#include <algorithm>
#include <chrono>
#include <list>
#include <mutex>
#include <unordered_map>
#include <vector>

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>

namespace xqt {

namespace {
fs::path pathOf(const std::string& utf8) { return fs::path(std::u8string(utf8.begin(), utf8.end())); }
std::string utf8Of(const fs::path& p) {
    const std::u8string s = p.generic_u8string();
    return {s.begin(), s.end()};
}
std::string folded(const std::string& s) { return QString::fromStdString(s).toCaseFolded().toStdString(); }

bool isFile(const fs::path& p) {
    std::error_code ec;
    return fs::is_regular_file(p, ec);
}
}  // namespace

/// The files of a vault by their names (case folded): their paths from its folder.
struct Vault::Files {
    fs::path root;
    std::mutex mutex;
    std::unordered_map<std::string, std::vector<std::string>> byName;
    std::optional<std::chrono::steady_clock::time_point> listed;

    /// List them (again, if that was some time ago). False: nothing new to look at.
    bool list() {
        const auto now = std::chrono::steady_clock::now();
        if (listed && now - *listed < std::chrono::seconds(RELIST_SECONDS)) {
            return false;
        }
        byName.clear();
        size_t count = 0;
        std::error_code ec;
        for (auto it = fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied, ec);
             !ec && it != fs::recursive_directory_iterator() && count < MAX_FILES; it.increment(ec)) {
            std::error_code fec;
            const std::string name = utf8Of(it->path().filename());
            if (it->is_directory(fec)) {
                if (name.front() == '.') {  // (".obsidian", ".trash", ".git")
                    it.disable_recursion_pending();
                }
            } else if (name.front() != '.') {
                byName[folded(name)].push_back(utf8Of(it->path().lexically_relative(root)));
                ++count;
            }
        }
        for (auto& [name, paths]: byName) {  // (the shortest path first, as Obsidian takes it)
            std::sort(paths.begin(), paths.end(), [](const std::string& a, const std::string& b) {
                return std::pair(std::count(a.begin(), a.end(), '/'), a) < std::pair(std::count(b.begin(), b.end(), '/'), b);
            });
        }
        listed = std::chrono::steady_clock::now();
        return true;
    }
};

Vault::Vault(fs::path root): folder(std::move(root)) {
    QFile settings(QString::fromStdString(utf8Of(folder / ".obsidian" / "app.json")));
    if (settings.open(QIODevice::ReadOnly) && settings.size() < (1 << 20)) {
        const QJsonObject o = QJsonDocument::fromJson(settings.readAll()).object();
        attachments = o.value(QLatin1String("attachmentFolderPath")).toString().toStdString();
        const QString where = o.value(QLatin1String("newFileLocation")).toString();
        notes = where == QLatin1String("current")  ? std::string("./")
                : where == QLatin1String("folder") ? o.value(QLatin1String("newFileFolderPath")).toString().toStdString()
                                                   : std::string();
        standardLinks = o.value(QLatin1String("useMarkdownLinks")).toBool();
        strictLines = o.value(QLatin1String("strictLineBreaks")).toBool();
    }
    static std::mutex mutex;
    static std::list<std::shared_ptr<Files>> kept;  // (the last two vaults)
    std::lock_guard lock(mutex);
    auto it = std::find_if(kept.begin(), kept.end(), [&](const auto& f) { return f->root == folder; });
    if (it == kept.end()) {
        kept.push_front(std::make_shared<Files>());
        kept.front()->root = folder;
        if (kept.size() > 2) {
            kept.pop_back();
        }
    } else {
        kept.splice(kept.begin(), kept, it);
    }
    files = kept.front();
}

std::optional<Vault> Vault::of(const fs::path& file) {
    for (fs::path dir = file.parent_path(); !dir.empty(); dir = dir.parent_path()) {
        std::error_code ec;
        if (fs::is_directory(dir / ".obsidian", ec)) {
            return Vault(dir);
        }
        if (dir == dir.parent_path()) {
            break;
        }
    }
    return std::nullopt;
}

fs::path Vault::attachmentFolder(const fs::path& note) const { return inVault(note, attachments); }
fs::path Vault::noteFolder(const fs::path& note) const { return inVault(note, notes); }

fs::path Vault::inVault(const fs::path& note, std::string path) const {
    const bool beside = path.rfind("./", 0) == 0 || path == ".";
    while (!path.empty() && (path.front() == '/' || (beside && path.front() == '.'))) {
        path.erase(0, 1);
    }
    while (!path.empty() && path.back() == '/') {
        path.pop_back();
    }
    const fs::path in = beside ? note.parent_path() : folder;
    const fs::path to = path.empty() ? in : (in / pathOf(path)).lexically_normal();
    // (never outside the vault, whatever the setting says)
    const fs::path inside = to.lexically_relative(folder);
    return inside.empty() || *inside.begin() == ".." ? folder : to;
}

std::string Vault::linkName(const fs::path& file) const {
    const std::string name = utf8Of(file.filename());
    const std::string path = utf8Of(file.lexically_relative(folder));
    std::lock_guard lock(files->mutex);
    files->list();
    const auto it = files->byName.find(folded(name));
    const bool other = it != files->byName.end() &&
                       std::any_of(it->second.begin(), it->second.end(), [&](const std::string& p) { return p != path; });
    return other ? path : name;
}

std::string Vault::find(const std::string& path) const {
    std::string wanted = path;
    while (!wanted.empty() && (wanted.front() == '/' || wanted.rfind("../", 0) == 0 || wanted.rfind("./", 0) == 0)) {
        wanted.erase(0, wanted.find('/') + 1);
    }
    if (wanted.empty()) {
        return {};
    }
    if (const fs::path file = folder / pathOf(wanted); isFile(file)) {
        return utf8Of(file);
    }
    wanted = folded(wanted);
    const std::string name = wanted.substr(wanted.rfind('/') + 1);
    std::lock_guard lock(files->mutex);
    do {
        const auto it = files->byName.find(name);
        for (const std::string& p: it == files->byName.end() ? std::vector<std::string>{} : it->second) {
            const std::string low = folded(p);
            const bool ends = name == wanted || (low.size() > wanted.size() &&
                                                 low.compare(low.size() - wanted.size() - 1, std::string::npos, "/" + wanted) == 0);
            if (ends && isFile(folder / pathOf(p))) {
                return utf8Of(folder / pathOf(p));
            }
        }
    } while (files->list());
    return {};
}

}  // namespace xqt
