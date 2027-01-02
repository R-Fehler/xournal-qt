#include "LinkSuggestions.h"

#include <algorithm>
#include <map>
#include <optional>
#include <tuple>

#include "session/DocumentLink.h"
#include "session/Vault.h"

#include "DocumentFiles.h"
#include "DocumentLinks.h"
#include "LibraryIndex.h"
#include "Paths.h"
#include "WikiFiles.h"

namespace xqt::LinkSuggestions {

namespace {
/// How well a name fits: it begins with what is typed, a word of it does, it has it (-1: not at all)
int rankOf(const QString& name, const QString& typed) {
    const QString folded = name.toCaseFolded();
    qsizetype at = folded.indexOf(typed);
    if (at <= 0) {
        return static_cast<int>(at);
    }
    for (; at > 0; at = folded.indexOf(typed, at + 1)) {
        if (!folded.at(at - 1).isLetterOrNumber()) {
            return 1;
        }
    }
    return 2;
}
}  // namespace

std::vector<LinkSuggestion> find(const LibraryIndex& index, const md::obsidian::TypedLink& typed, const fs::path& from) {
    std::vector<LinkSuggestion> out;
    if (from.empty()) {
        return out;  // (a new document: no place yet that a path could start from)
    }
    const auto vault = Vault::of(from);
    const bool wiki = typed.embed || (vault && !vault->markdownLinks());
    const QString wanted = QString::fromStdString(typed.text).toCaseFolded();
    struct Found {
        int rank;
        size_t away;
        QString name;
        bool alias;
        fs::path file;
    };
    std::vector<Found> found;
    std::map<QString, int> named;  // (how many have a name)
    index.eachName([&](const fs::path& file, const QStringList& aliases) {
        if (vault && !isWithin(file, vault->root())) {
            return;
        }
        ++named[qstr(file.filename()).toCaseFolded()];
        if (file == from) {
            return;
        }
        const QString name = qstr(DocumentFiles::isMarkdownFile(file) ? file.stem() : file.filename());
        const size_t away = WikiFiles::distance(from.parent_path(), file.parent_path());
        if (const int rank = rankOf(name, wanted); rank >= 0) {
            found.push_back({rank, away, name, false, file});
        }
        for (const QString& alias: aliases) {
            if (const int rank = rankOf(alias, wanted); rank >= 0 && !wanted.isEmpty()) {
                found.push_back({rank, away, alias, true, file});
            }
        }
    });
    const auto shown = std::min(LIMIT, found.size());
    std::partial_sort(found.begin(), found.begin() + static_cast<std::ptrdiff_t>(shown), found.end(),
                      [](const Found& a, const Found& b) {
                          return std::tie(a.rank, a.alias, a.away, a.name, a.file) <
                                 std::tie(b.rank, b.alias, b.away, b.name, b.file);
                      });
    found.resize(shown);
    for (const Found& f: found) {
        LinkSuggestion s;
        s.name = f.name.toStdString();
        const bool note = DocumentFiles::isMarkdownFile(f.file);
        const fs::path top = vault ? vault->root() : index.root();
        s.detail = f.alias ? qstr(note ? f.file.stem() : f.file.filename()).toStdString()
                           : qstr(f.file.parent_path().lexically_relative(top)).toStdString();
        if (s.detail == ".") {
            s.detail.clear();
        }
        if (wiki) {
            fs::path path = named[qstr(f.file.filename()).toCaseFolded()] > 1 ? f.file.lexically_relative(top)
                                                                              : f.file.filename();
            if (note) {
                path.replace_extension();
            }
            s.text = "[[" + qstr(path.generic_string()).toStdString() +
                     (f.alias ? (typed.inTable ? "\\|" : "|") + s.name : std::string()) + "]]";
        } else {
            s.text = links::markdown(f.name, DocumentLinks::linkToFile(f.file, from)).toStdString();
        }
        out.push_back(std::move(s));
    }
    return out;
}

}  // namespace xqt::LinkSuggestions
