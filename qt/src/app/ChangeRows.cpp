#include "ChangeRows.h"

#include <QTextBlock>
#include <QTextDocument>
#include <QTextLayout>
#include <algorithm>

#include "SourceChanges.h"

namespace xqt {

namespace {
constexpr int AROUND = 3;          ///< lines shown before and after a change
constexpr int LEAST_FOLDED = 3;    ///< fewer are not worth a fold
constexpr int MOST_LETTERS = 4000;  ///< of a line; the rest is "…"
constexpr int TAB = 4;

/// Lines of a text together (from 0)
QString textOf(const QTextDocument& d, int line, int count) {
    QStringList lines;
    QTextBlock b = d.findBlockByNumber(line);
    for (int i = 0; i < count && b.isValid(); ++i, b = b.next()) {
        lines << b.text();
    }
    return lines.join(u'\n');
}

/// Marks in a text by its lines
std::vector<std::vector<diff::Range>> byLine(const QString& text, const std::vector<diff::Range>& marks) {
    std::vector<std::vector<diff::Range>> lines;
    auto m = marks.begin();
    for (qsizetype start = 0; start <= text.size();) {
        qsizetype end = text.indexOf(u'\n', start);
        end = end < 0 ? text.size() : end;
        auto& own = lines.emplace_back();
        for (; m != marks.end() && m->start < end; ++m) {
            own.push_back({m->start - static_cast<int>(start), m->length});
        }
        start = end + 1;
    }
    return lines;
}
}  // namespace

ChangeRows::ChangeRows(QObject* parent): QAbstractListModel(parent) {}
ChangeRows::~ChangeRows() { setDocument(nullptr); }

void ChangeRows::setDocument(SourceDocument* document) {
    if (shown == document) {
        return;
    }
    if (shown) {
        disconnect(shown->changes(), nullptr, this, nullptr);
        shown->changes()->letOld();
    }
    shown = document;
    if (shown) {
        SourceChanges* changes = shown->changes();
        connect(changes, &SourceChanges::changed, this, [this] {
            unfolded.clear();
            build();
        });
        connect(changes, &SourceChanges::oldColoured, this, [this] {
            if (!rows.empty()) {
                Q_EMIT dataChanged(index(0), index(count() - 1), {OldTextRole});
            }
        });
    }
    build();
    Q_EMIT asked();
}

void ChangeRows::setBase(int base) {
    if (compared != base && (base == SourceChanges::Saved || base == SourceChanges::Opened)) {
        compared = base;
        unfolded.clear();
        build();
        Q_EMIT asked();
    }
}

void ChangeRows::setBeside(bool on) {
    if (two != on) {
        two = on;
        build();
        Q_EMIT asked();
    }
}

void ChangeRows::setOnly(int hunk) {
    if (single != hunk) {
        single = hunk;
        build();
        Q_EMIT asked();
    }
}

void ChangeRows::build() {
    beginResetModel();
    rows.clear();
    words.clear();
    const QTextDocument* text = shown ? shown->editorText() : nullptr;
    if (text) {
        const auto& hunks = shown->changes()->hunks(static_cast<SourceChanges::Base>(compared));
        const QTextDocument* old = hunks.empty() || single < -1 ? nullptr : shown->changes()->old(static_cast<SourceChanges::Base>(compared));
        int line = 0, oldLine = 0;  // (of the lines that are the same: where they go on)
        const auto same = [&](int until, bool first, bool last) {
            const int count = until - line;
            const int before = first ? 0 : AROUND, after = last ? 0 : AROUND;
            const bool folds = count - before - after >= LEAST_FOLDED && !unfolded.count(line);
            for (int i = 0; i < count;) {
                if (folds && i == before) {
                    const int hidden = count - before - after;
                    rows.push_back({Folded, oldLine + i, line + i, -1, false, hidden});
                    i += hidden;
                } else {
                    rows.push_back({Same, oldLine + i, line + i, -1, false, 0});
                    ++i;
                }
            }
        };
        for (size_t n = 0; old && n < hunks.size(); ++n) {
            const diff::Hunk& h = hunks[n];
            const int hunk = static_cast<int>(n);
            if (single >= 0 && hunk != single) {
                continue;
            }
            if (single < 0) {
                same(h.newLine, n == 0, false);
            }
            const size_t start = rows.size();
            if (two) {
                const QString a = textOf(*old, h.oldLine, h.oldCount), b = textOf(*text, h.newLine, h.newCount);
                for (const auto& [o, w]: diff::beside(h.oldCount ? a.split(u'\n') : QStringList(), h.newCount ? b.split(u'\n') : QStringList())) {
                    rows.push_back({Both, o < 0 ? -1 : h.oldLine + o, w < 0 ? -1 : h.newLine + w, hunk, false, 0});
                }
            } else {
                for (int i = 0; i < h.oldCount; ++i) {
                    rows.push_back({Removed, h.oldLine + i, -1, hunk, false, 0});
                }
                for (int i = 0; i < h.newCount; ++i) {
                    rows.push_back({Added, -1, h.newLine + i, hunk, false, 0});
                }
            }
            if (start < rows.size()) {
                rows[start].begins = true;
            }
            line = h.newLine + h.newCount;
            oldLine = h.oldLine + h.oldCount;
        }
        if (old && single < 0) {
            same(text->blockCount(), false, true);
        }
    }
    endResetModel();
    Q_EMIT rowsChanged();
}

void ChangeRows::unfold(int row) {
    if (row < 0 || row >= count() || rows[static_cast<size_t>(row)].kind != Folded) {
        return;
    }
    const Row fold = rows[static_cast<size_t>(row)];
    // (by where its lines that are the same begin: build)
    unfolded.insert(row == 0 ? fold.newLine : fold.newLine - AROUND);
    beginRemoveRows({}, row, row);
    rows.erase(rows.begin() + row);
    endRemoveRows();
    beginInsertRows({}, row, row + fold.folded - 1);
    std::vector<Row> lines;
    for (int i = 0; i < fold.folded; ++i) {
        lines.push_back({Same, fold.oldLine + i, fold.newLine + i, -1, false, 0});
    }
    rows.insert(rows.begin() + row, lines.begin(), lines.end());
    endInsertRows();
    Q_EMIT rowsChanged();
}

int ChangeRows::rowOf(int hunk) const {
    const auto it = std::find_if(rows.begin(), rows.end(), [hunk](const Row& r) { return r.hunk == hunk; });
    return it == rows.end() || hunk < 0 ? -1 : static_cast<int>(it - rows.begin());
}

int ChangeRows::hunkNear(int position) const {
    if (!shown || !shown->editorText()) {
        return -1;
    }
    const int line = shown->editorText()->findBlock(position).blockNumber();
    int best = -1, away = 0;
    const auto& hunks = shown->changes()->hunks(static_cast<SourceChanges::Base>(compared));
    for (size_t i = 0; i < hunks.size(); ++i) {
        const int end = hunks[i].newLine + std::max(1, hunks[i].newCount) - 1;
        const int d = line < hunks[i].newLine ? hunks[i].newLine - line : std::max(0, line - end);
        if (best < 0 || d < away) {
            best = static_cast<int>(i);
            away = d;
        }
    }
    return best;
}

const ChangeRows::Marks& ChangeRows::marksOf(int hunk) const {
    const auto it = words.find(hunk);
    if (it != words.end()) {
        return it->second;
    }
    Marks marks;
    const auto base = static_cast<SourceChanges::Base>(compared);
    const auto& hunks = shown->changes()->hunks(base);
    if (hunk >= 0 && hunk < static_cast<int>(hunks.size())) {
        const diff::Hunk& h = hunks[static_cast<size_t>(hunk)];
        const QString before = textOf(*shown->changes()->old(base), h.oldLine, h.oldCount);
        const QString after = textOf(*shown->editorText(), h.newLine, h.newCount);
        const diff::Words found = diff::words(before, after);
        marks = {byLine(before, found.before), byLine(after, found.after)};
    }
    return words.emplace(hunk, std::move(marks)).first->second;
}

/// A line in the colours its highlighter gave it, with its marks behind the words
QString ChangeRows::html(const QTextBlock& line, const std::vector<diff::Range>* marks, const char* mark) const {
    const QString text = line.text().left(MOST_LETTERS);
    const auto size = static_cast<int>(text.size());
    const auto formats = line.layout() ? line.layout()->formats() : QList<QTextLayout::FormatRange>();
    // Where the look may change
    std::vector<int> cuts{0, size};
    for (const auto& f: formats) {
        cuts.push_back(std::min(f.start, size));
        cuts.push_back(std::min(f.start + f.length, size));
    }
    if (marks) {
        for (const diff::Range& m: *marks) {
            cuts.push_back(std::min(m.start, size));
            cuts.push_back(std::min(m.start + m.length, size));
        }
    }
    std::sort(cuts.begin(), cuts.end());
    cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());

    QString out = QStringLiteral("<span style=\"white-space:pre-wrap\">");
    int column = 0;
    for (size_t c = 0; c + 1 < cuts.size(); ++c) {
        const int from = cuts[c], to = cuts[c + 1];
        QString style;
        for (const auto& f: formats) {
            if (f.start <= from && f.start + f.length >= to) {
                if (f.format.hasProperty(QTextFormat::ForegroundBrush)) {
                    style += QStringLiteral("color:%1;").arg(f.format.foreground().color().name());
                }
                if (f.format.fontWeight() > QFont::Normal) {
                    style += QStringLiteral("font-weight:600;");
                }
                if (f.format.fontItalic()) {
                    style += QStringLiteral("font-style:italic;");
                }
            }
        }
        if (marks && std::any_of(marks->begin(), marks->end(), [&](const diff::Range& m) { return m.start <= from && m.start + m.length >= to; })) {
            style += QStringLiteral("background-color:%1;").arg(QLatin1String(mark));
        }
        QString part;
        for (int i = from; i < to; ++i) {
            if (text[i] == u'\t') {
                const int wide = TAB - column % TAB;
                part += QString(wide, u' ');
                column += wide;
            } else {
                part += text[i];
                ++column;
            }
        }
        part = part.toHtmlEscaped();
        out += style.isEmpty() ? part : QStringLiteral("<span style=\"%1\">%2</span>").arg(style, part);
    }
    if (line.length() - 1 > MOST_LETTERS) {
        out += QStringLiteral(" …");
    }
    return out + QStringLiteral("</span>");
}

QString ChangeRows::oldHtml(const Row& row) const {
    if (row.oldLine < 0 || row.kind == Folded) {
        return {};
    }
    const auto base = static_cast<SourceChanges::Base>(compared);
    const std::vector<diff::Range>* marks = nullptr;
    if (row.hunk >= 0) {
        const auto& lines = marksOf(row.hunk).before;
        const auto i = static_cast<size_t>(row.oldLine - shown->changes()->hunks(base)[static_cast<size_t>(row.hunk)].oldLine);
        marks = i < lines.size() ? &lines[i] : nullptr;
    }
    return html(shown->changes()->old(base)->findBlockByNumber(row.oldLine), marks, "#ffb8b0");
}

QString ChangeRows::newHtml(const Row& row) const {
    if (row.newLine < 0 || row.kind == Folded) {
        return {};
    }
    const std::vector<diff::Range>* marks = nullptr;
    if (row.hunk >= 0) {
        const auto& lines = marksOf(row.hunk).after;
        const auto& hunks = shown->changes()->hunks(static_cast<SourceChanges::Base>(compared));
        const auto i = static_cast<size_t>(row.newLine - hunks[static_cast<size_t>(row.hunk)].newLine);
        marks = i < lines.size() ? &lines[i] : nullptr;
    }
    return html(shown->editorText()->findBlockByNumber(row.newLine), marks, "#9be3ac");
}

int ChangeRows::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : count(); }

QVariant ChangeRows::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= count() || !shown || !shown->editorText()) {
        return {};
    }
    const Row& row = rows[static_cast<size_t>(index.row())];
    switch (role) {
        case KindRole:
            return row.kind;
        case OldNumberRole:
            return row.oldLine + 1;
        case NewNumberRole:
            return row.newLine + 1;
        case OldTextRole:
            return oldHtml(row);
        case NewTextRole:
            return newHtml(row);
        case HunkRole:
            return row.hunk;
        case BeginsRole:
            return row.begins;
        case FoldedRole:
            return row.folded;
        default:
            return {};
    }
}

QHash<int, QByteArray> ChangeRows::roleNames() const {
    return {{KindRole, "kind"}, {OldNumberRole, "oldNumber"}, {NewNumberRole, "newNumber"}, {OldTextRole, "oldText"},
            {NewTextRole, "newText"}, {HunkRole, "hunk"}, {BeginsRole, "begins"}, {FoldedRole, "folded"}};
}

}  // namespace xqt
