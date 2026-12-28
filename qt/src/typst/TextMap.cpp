#include "TextMap.h"

#include <QHash>
#include <algorithm>

namespace xqt::typst {

namespace {
/// Past this many changed lines the texts are matched only at their beginning and end (Myers costs D²)
constexpr int MAX_CHANGES = 2000;

/// The common beginning and end of two lines
std::pair<qsizetype, qsizetype> commonEnds(QStringView x, QStringView y) {
    qsizetype p = 0;
    while (p < x.size() && p < y.size() && x[p] == y[p]) {
        ++p;
    }
    qsizetype s = 0;
    while (s < x.size() - p && s < y.size() - p && x[x.size() - 1 - s] == y[y.size() - 1 - s]) {
        ++s;
    }
    return {p, s};
}
}  // namespace

qsizetype TextMap::Lines::length(size_t line) const {
    // (without its line break; the last line: up to the end, as if one followed)
    return starts[line + 1] - 1 - starts[line];
}

size_t TextMap::Lines::lineOf(qsizetype position) const {
    const auto after = std::upper_bound(starts.begin(), starts.end() - 1, position);
    return static_cast<size_t>(std::max<std::ptrdiff_t>(0, (after - starts.begin()) - 1));
}

TextMap::Lines TextMap::split(const QString& text) {
    Lines l;
    l.text = text;
    l.starts.push_back(0);
    for (qsizetype i = 0; i < text.size(); ++i) {
        if (text[i] == u'\n') {
            l.starts.push_back(i + 1);
        }
    }
    l.starts.push_back(text.size() + 1);  // (the end: one past, as if a line break followed)
    return l;
}

TextMap::TextMap(const QString& before, const QString& after): a(split(before)), b(split(after)) {
    // Lines as numbers (the same text, the same number)
    QHash<QStringView, int> ids;
    const auto idsOf = [&](const Lines& l) {
        std::vector<int> out(l.count());
        for (size_t i = 0; i < l.count(); ++i) {
            auto it = ids.constFind(l.line(i));
            if (it == ids.constEnd()) {
                it = ids.insert(l.line(i), static_cast<int>(ids.size()));
            }
            out[i] = it.value();
        }
        return out;
    };
    const std::vector<int> x = idsOf(a), y = idsOf(b);
    // The same beginning and end
    size_t head = 0;
    while (head < x.size() && head < y.size() && x[head] == y[head]) {
        same.emplace_back(head, head);
        ++head;
    }
    size_t tail = 0;
    while (tail < x.size() - head && tail < y.size() - head && x[x.size() - 1 - tail] == y[y.size() - 1 - tail]) {
        ++tail;
    }
    // Myers between them: the furthest reaching paths of each number of changes, kept to trace the way back
    const int n = static_cast<int>(x.size() - head - tail), m = static_cast<int>(y.size() - head - tail);
    const auto X = [&](int i) { return x[head + static_cast<size_t>(i)]; };
    const auto Y = [&](int j) { return y[head + static_cast<size_t>(j)]; };
    std::vector<std::pair<size_t, size_t>> middle;
    if (n > 0 && m > 0) {
        const int maxD = std::min(n + m, MAX_CHANGES);
        const int offset = maxD + 1;
        std::vector<int> v(static_cast<size_t>(2 * maxD + 3), 0);
        std::vector<std::vector<int>> trace;
        int found = -1;
        for (int d = 0; d <= maxD && found < 0; ++d) {
            trace.push_back(v);
            for (int k = -d; k <= d; k += 2) {
                int i = (k == -d || (k != d && v[offset + k - 1] < v[offset + k + 1])) ? v[offset + k + 1]
                                                                                       : v[offset + k - 1] + 1;
                int j = i - k;
                while (i < n && j < m && X(i) == Y(j)) {
                    ++i, ++j;
                }
                v[offset + k] = i;
                if (i >= n && j >= m) {
                    found = d;
                    break;
                }
            }
        }
        if (found >= 0) {
            // Back from the end: the diagonal steps are the matched lines
            int i = n, j = m;
            for (int d = found; d > 0; --d) {
                const std::vector<int>& pv = trace[static_cast<size_t>(d)];
                const int k = i - j;
                const bool down = k == -d || (k != d && pv[offset + k - 1] < pv[offset + k + 1]);
                const int pk = down ? k + 1 : k - 1;
                const int pi = pv[offset + pk], pj = pi - pk;
                const int si = down ? pi : pi + 1, sj = down ? pj + 1 : pj;
                while (i > si && j > sj) {
                    --i, --j;
                    middle.emplace_back(head + static_cast<size_t>(i), head + static_cast<size_t>(j));
                }
                i = pi, j = pj;
            }
            while (i > 0 && j > 0) {
                --i, --j;
                middle.emplace_back(head + static_cast<size_t>(i), head + static_cast<size_t>(j));
            }
            std::reverse(middle.begin(), middle.end());
        }
    }
    same.insert(same.end(), middle.begin(), middle.end());
    for (size_t t = tail; t > 0; --t) {
        same.emplace_back(x.size() - t, y.size() - t);
    }
}

qsizetype TextMap::map(qsizetype position, bool backwards) const {
    const Lines& from = backwards ? b : a;
    const Lines& to = backwards ? a : b;
    const auto fromOf = [&](const std::pair<size_t, size_t>& s) { return backwards ? s.second : s.first; };
    const auto toOf = [&](const std::pair<size_t, size_t>& s) { return backwards ? s.first : s.second; };
    position = std::clamp<qsizetype>(position, 0, from.text.size());
    const size_t line = from.lineOf(position);
    const qsizetype column = position - from.starts[line];
    // The matched lines around it
    const auto next = std::lower_bound(same.begin(), same.end(), line,
                                       [&](const std::pair<size_t, size_t>& s, size_t l) { return fromOf(s) < l; });
    if (next != same.end() && fromOf(*next) == line) {
        const size_t there = toOf(*next);
        return to.starts[there] + std::min(column, to.length(there));
    }
    // In changed lines: between the matched ones before and after, the same line of the changed ones there
    const size_t fromFirst = next == same.begin() ? 0 : fromOf(*(next - 1)) + 1;
    const size_t toFirst = next == same.begin() ? 0 : toOf(*(next - 1)) + 1;
    const size_t toEnd = next == same.end() ? to.count() : toOf(*next);
    if (toFirst >= toEnd) {
        // (the lines went: where they were, at the start of what follows)
        return toEnd < to.count() ? to.starts[toEnd] : to.text.size();
    }
    const size_t there = std::min(toFirst + (line - fromFirst), toEnd - 1);
    const QStringView was = from.line(line), now = to.line(there);
    const auto [prefix, suffix] = commonEnds(was, now);
    qsizetype at = column <= prefix                 ? column
                   : column >= was.size() - suffix ? now.size() - (was.size() - column)
                                                   : std::min(prefix, now.size());
    return to.starts[there] + std::clamp<qsizetype>(at, 0, now.size());
}

}  // namespace xqt::typst
