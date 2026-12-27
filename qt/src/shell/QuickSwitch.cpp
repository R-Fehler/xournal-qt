#include "QuickSwitch.h"

#include <algorithm>
#include <functional>
#include <unordered_set>
#include <utility>

#include "session/FuzzyQuery.h"

#include "DocumentFiles.h"
#include "LibraryIndex.h"

namespace xqt {

namespace {
QString qstr(const fs::path& p) { return QString::fromStdString(p.string()); }
QString folded(const QString& s) { return LibraryIndex::simplified(s).toCaseFolded(); }
/// A loop of symbolic links (as in DocumentFiles::scanRecursive)
constexpr int DEEPEST = 32;
}  // namespace

QuickSwitchModel::QuickSwitchModel(QObject* parent): QAbstractListModel(parent) {}

int QuickSwitchModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : count(); }

const QuickSwitchModel::Entry* QuickSwitchModel::at(int row) const {
    return row >= 0 && row < count() ? &rows[static_cast<size_t>(row)]->entry : nullptr;
}

QString QuickSwitchModel::pathAt(int row) const {
    const Entry* e = at(row);
    return e ? e->path : QString();
}

int QuickSwitchModel::rowOf(const QString& path) const {
    const auto it = std::find_if(rows.begin(), rows.end(), [&](const Listed* l) { return l->entry.path == path; });
    return path.isEmpty() || it == rows.end() ? -1 : static_cast<int>(it - rows.begin());
}

QVariant QuickSwitchModel::data(const QModelIndex& index, int role) const {
    const Entry* e = index.isValid() ? at(index.row()) : nullptr;
    if (!e) {
        return {};
    }
    switch (role) {
        case GroupRole:
            return e->group == Open        ? QStringLiteral("open")
                   : e->group == Recent    ? QStringLiteral("recent")
                   : e->group == Documents ? QStringLiteral("document")
                                           : QStringLiteral("library");
        case NameRole:
            return e->name;
        case PlaceRole:
            return e->place;
        case PathRole:
            return e->path;
        case KindRole:
            return e->kind;
        case ModifiedRole:
            return e->modified;
        default:
            return {};
    }
}

QHash<int, QByteArray> QuickSwitchModel::roleNames() const {
    return {{GroupRole, "group"}, {NameRole, "name"}, {PlaceRole, "place"},
            {PathRole, "path"},   {KindRole, "kind"}, {ModifiedRole, "modified"}};
}

void QuickSwitchModel::setQuery(const QString& q) {
    if (q == text) {
        return;
    }
    text = q;
    Q_EMIT queryChanged();
    filter();
}

void QuickSwitchModel::setFuzzy(bool on) {
    if (on != fuzzy) {
        fuzzy = on;
        filter();
    }
}

void QuickSwitchModel::setReading(bool on) {
    if (on != isReading) {
        isReading = on;
        Q_EMIT readingChanged();
    }
}

QuickSwitchModel::Listed QuickSwitchModel::listed(Entry e) {
    Listed l;
    l.name = folded(e.name);
    l.whole = e.place.isEmpty() ? l.name : folded(e.place) + u'/' + l.name;
    l.entry = std::move(e);
    return l;
}

void QuickSwitchModel::setEntries(std::vector<Entry> list) {
    beginResetModel();
    rows.clear();
    endResetModel();
    entries.clear();
    std::unordered_set<std::string> seen;
    for (Entry& e: list) {
        // (each file once, where it comes first; a new document has none)
        if (e.path.isEmpty() || seen.insert(e.path.toStdString()).second) {
            entries.push_back(listed(std::move(e)));
        }
    }
    markTwice();
    filter();
}

void QuickSwitchModel::setDocuments(std::vector<Entry> list) {
    beginResetModel();
    rows.clear();
    endResetModel();
    documents.clear();
    documents.reserve(std::min(list.size(), MAX_DOCUMENTS));
    for (Entry& e: list) {
        if (documents.size() == MAX_DOCUMENTS) {
            break;
        }
        e.group = Documents;
        documents.push_back(listed(std::move(e)));
    }
    markTwice();
    filter();
}

void QuickSwitchModel::markTwice() {
    std::unordered_set<std::string> above;
    for (const Listed& l: entries) {
        if (l.entry.group != Libraries && !l.entry.path.isEmpty()) {
            above.insert(l.entry.path.toStdString());
        }
    }
    for (Listed& l: documents) {
        l.twice = above.contains(l.entry.path.toStdString());
    }
}

int QuickSwitchModel::rank(const Listed& l, const QStringList& words) const {
    int worst = 0;
    for (const QString& w: words) {
        const qsizetype at = l.name.indexOf(w);
        int r = 3;  // in the folder
        if (at == 0) {
            r = 0;
        } else if (at > 0) {
            r = 2;
            for (qsizetype i = at; i >= 0; i = l.name.indexOf(w, i + 1)) {
                if (i > 0 && !l.name.at(i - 1).isLetterOrNumber()) {
                    r = 1;  // (a word starts with it)
                    break;
                }
            }
        } else if (!l.whole.contains(w)) {
            return -1;
        }
        worst = std::max(worst, r);
    }
    return worst;
}

void QuickSwitchModel::filter() {
    const QString asked = text.trimmed();
    const QStringList words = folded(asked).split(u' ', Qt::SkipEmptyParts);
    const FuzzyQuery expression = fuzzy && !asked.isEmpty() ? FuzzyQuery(asked) : FuzzyQuery();

    std::vector<const Listed*> next;
    auto take = [&](const std::vector<Listed>& from, Group group, int most) {
        std::vector<std::pair<int, const Listed*>> found;
        for (const Listed& l: from) {
            if (l.entry.group != group || l.twice) {
                continue;
            }
            int r = 0;
            if (expression.isValid()) {
                const auto match = expression.matchName(l.entry.name, l.entry.place);
                r = expression.evaluate([&](size_t t) { return match.found[t] != 0; }) ? -match.score : 1;
                if (r > 0) {
                    continue;
                }
            } else if ((r = rank(l, words)) < 0) {
                continue;
            }
            found.emplace_back(r, &l);
        }
        // (equally good ones stay as they come: the one used last first)
        std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        for (size_t i = 0; i < found.size() && i < static_cast<size_t>(most); ++i) {
            next.push_back(found[i].second);
        }
    };
    take(entries, Open, MAX_SHOWN);
    take(entries, Recent, asked.isEmpty() ? RECENT_AT_FIRST : MAX_SHOWN);
    if (!asked.isEmpty()) {  // (all of them would only be in the way of the libraries)
        take(documents, Documents, MAX_SHOWN);
    }
    take(entries, Libraries, MAX_SHOWN);
    beginResetModel();
    rows = std::move(next);
    endResetModel();
    Q_EMIT countChanged();
}

std::vector<QuickSwitchModel::Entry> QuickSwitchModel::scan(const std::vector<Source>& libraries,
                                                            const std::atomic<bool>& stop) {
    std::vector<Entry> found;
    std::unordered_set<std::string> seen;  // (a library inside another one)
    for (const Source& s: libraries) {
        std::function<void(const fs::path&, const QString&, int)> walk = [&](const fs::path& dir, const QString& place,
                                                                            int depth) {
            if (stop || found.size() >= MAX_DOCUMENTS) {
                return;
            }
            const auto listing = DocumentFiles::scan(dir, s.include);
            for (const DocumentItem& item: listing.items) {
                if (found.size() < MAX_DOCUMENTS && seen.insert(item.main().string()).second) {
                    found.push_back({Documents, QString::fromStdString(item.name()), place, qstr(item.main()),
                                     QString::fromLatin1(item.kindName())});
                }
            }
            if (depth < DEEPEST) {
                for (const fs::path& f: listing.folders) {
                    walk(f, place + u'/' + QString::fromStdString(f.filename().string()), depth + 1);
                }
            }
        };
        walk(s.root, s.name, 0);
    }
    return found;
}

}  // namespace xqt
