#include "WikiFiles.h"

#include <algorithm>

#include "DocumentFiles.h"
#include "Paths.h"
#include "session/DocumentLink.h"

namespace xqt {

WikiFiles::WikiFiles(const std::vector<fs::path>& files) {
    for (const fs::path& f: files) {
        if (all.insert(f).second) {
            names[qstr(f.filename()).toCaseFolded()].push_back(f);
            stems[qstr(f.stem()).toCaseFolded()].push_back(f);
        }
    }
}

size_t WikiFiles::distance(const fs::path& a, const fs::path& b) {
    auto ai = a.begin();
    auto bi = b.begin();
    while (ai != a.end() && bi != b.end() && *ai == *bi) {
        ++ai;
        ++bi;
    }
    return static_cast<size_t>(std::distance(ai, a.end()) + std::distance(bi, b.end()));
}

fs::path WikiFiles::find(const QString& path, const fs::path& folder) const {
    return find(
            path, folder, [this](const fs::path& f) { return all.count(f) > 0; },
            [this](const QString& name, bool byStem) {
                const auto& in = byStem ? stems : names;
                const auto it = in.find(name.toCaseFolded());
                return it == in.end() ? std::vector<fs::path>{} : it->second;
            });
}

fs::path WikiFiles::find(const QString& written, const fs::path& folder,
                         const std::function<bool(const fs::path&)>& isFile,
                         const std::function<std::vector<fs::path>(const QString&, bool)>& named) {
    // ("/Projects/Plan": from the top of the library, as any path below)
    const QString path = written.startsWith(QLatin1Char('/')) ? written.mid(1) : written;
    if (path.isEmpty()) {
        return {};
    }
    if (path.size() == written.size()) {
        for (const QString& candidate: {path, path + QStringLiteral(".md")}) {
            if (const fs::path file = links::resolvePath(folder, candidate); isFile(file)) {
                return file;
            }
        }
    }
    // By its whole name ("Plan.md", "figure.png"), else the name is one without an extension ("Plan", "v1.2 notes"):
    // a Markdown file first (Obsidian), then any document of that name
    const QString name = path.section(QLatin1Char('/'), -1);
    const QString dir = path.contains(QLatin1Char('/')) ? path.section(QLatin1Char('/'), 0, -2) : QString();
    for (const bool byStem: {false, true}) {
        const std::vector<fs::path> found = named(name, byStem);
        const fs::path* best = nullptr;
        for (const fs::path& f: found) {
            // (a path in the link: the folder must end with it)
            if (!dir.isEmpty() && !qstr(f.parent_path().generic_string()).endsWith(QLatin1Char('/') + dir, Qt::CaseInsensitive)) {
                continue;
            }
            const auto rank = [&](const fs::path& p) {
                return std::pair(byStem && !DocumentFiles::isMarkdownFile(p), distance(folder, p.parent_path()));
            };
            if (!best || rank(f) < rank(*best)) {
                best = &f;
            }
        }
        if (best) {
            return *best;
        }
    }
    return {};
}

}  // namespace xqt
