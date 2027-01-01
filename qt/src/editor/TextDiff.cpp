#include "TextDiff.h"

#include <algorithm>
#include <cstring>
#include <string>

extern "C" {
#include "xdiff.h"
}

namespace xqt::diff {

namespace {
constexpr qsizetype MOST_LETTERS = 100'000;  ///< a longer hunk has no words marked
constexpr int MOST_PAIRS = 10'000;           ///< of lines looked at for their likeness
constexpr double ALIKE = 0.4;                ///< the share of common words from which two lines are the same one, changed
constexpr double ALL_NEW = 0.7;              ///< the share of marked letters from which a line has no marks

int take(long oldLine, long oldCount, long newLine, long newCount, void* list) {
    static_cast<std::vector<Hunk>*>(list)->push_back({static_cast<int>(oldLine), static_cast<int>(oldCount),
                                                      static_cast<int>(newLine), static_cast<int>(newCount)});
    return 0;
}

/// The lines of two texts that all end in "\n" (from 0)
std::vector<Hunk> compare(std::string& before, std::string& after, unsigned long flags) {
    std::vector<Hunk> found;
    mmfile_t a{before.data(), static_cast<long>(before.size())}, b{after.data(), static_cast<long>(after.size())};
    xpparam_t how;
    std::memset(&how, 0, sizeof how);
    how.flags = flags;
    xdemitconf_t what;
    std::memset(&what, 0, sizeof what);
    what.hunk_func = take;
    xdemitcb_t to;
    std::memset(&to, 0, sizeof to);
    to.priv = &found;
    if (xdl_diff(&a, &b, &how, &what, &to) < 0) {
        return {};
    }
    return found;
}

/// A word, a sign, or what is between words
struct Token {
    int start = 0, length = 0;
    bool space = false;
};

bool isIdeograph(QChar c) {
    const auto s = c.script();
    return s == QChar::Script_Han || s == QChar::Script_Hiragana || s == QChar::Script_Katakana;
}
bool isBlank(QChar c) { return c.isSpace() && c != u'\n'; }

std::vector<Token> tokensOf(const QString& text) {
    std::vector<Token> tokens;
    const auto size = static_cast<int>(text.size());
    for (int i = 0; i < size;) {
        const int start = i;
        const QChar c = text[i];
        ++i;
        bool space = false;
        if (c == u'\n') {
            space = true;
        } else if (isBlank(c)) {
            space = true;
            while (i < size && isBlank(text[i])) {
                ++i;
            }
        } else if (c.isHighSurrogate() && i < size && text[i].isLowSurrogate()) {
            ++i;
        } else if ((c.isLetterOrNumber() || c == u'_') && !isIdeograph(c)) {
            while (i < size && (text[i].isLetterOrNumber() || text[i] == u'_' || text[i].isMark()) && !isIdeograph(text[i])) {
                ++i;
            }
        }
        while (!space && i < size && text[i].isMark()) {
            ++i;  // (what belongs to the letter before it)
        }
        tokens.push_back({start, i - start, space});
    }
    return tokens;
}

/// Each token as a line (a break as a space: a text that only runs differently is the same)
std::string asLines(const QString& text, const std::vector<Token>& tokens) {
    std::string lines;
    for (const Token& t: tokens) {
        if (text[t.start] == u'\n') {
            lines += ' ';
        } else {
            lines += QStringView(text).mid(t.start, t.length).toUtf8().toStdString();
        }
        lines += '\n';
    }
    return lines;
}

/// The marks of one side: put together where only blanks are between them, cut at the ends of lines, and none in lines
/// that are marked nearly as a whole
std::vector<Range> tidy(const QString& text, std::vector<Range> marks) {
    std::vector<Range> joined;
    for (const Range& m: marks) {
        if (!joined.empty()) {
            Range& last = joined.back();
            const int end = last.start + last.length;
            const QStringView between = QStringView(text).mid(end, m.start - end);
            if (std::all_of(between.begin(), between.end(), isBlank)) {
                last.length = m.start + m.length - last.start;
                continue;
            }
        }
        joined.push_back(m);
    }
    std::vector<Range> out;
    auto mark = joined.begin();
    for (qsizetype begin = 0; begin <= text.size();) {
        qsizetype end = text.indexOf(u'\n', begin);
        end = end < 0 ? text.size() : end;
        std::vector<Range> own;
        int marked = 0, letters = 0;
        for (qsizetype i = begin; i < end; ++i) {
            letters += text[i].isSpace() ? 0 : 1;
        }
        while (mark != joined.end() && mark->start + mark->length <= begin) {
            ++mark;
        }
        for (auto m = mark; m != joined.end() && m->start < end; ++m) {
            int from = std::max<int>(m->start, static_cast<int>(begin));
            int to = std::min<int>(m->start + m->length, static_cast<int>(end));
            // (words without the spaces beside them; only spaces: those)
            const QStringView words = QStringView(text).mid(from, std::max(0, to - from));
            if (!std::all_of(words.begin(), words.end(), isBlank)) {
                while (isBlank(text[from])) {
                    ++from;
                }
                while (isBlank(text[to - 1])) {
                    --to;
                }
            }
            if (from < to) {
                own.push_back({from, to - from});
                for (int i = from; i < to; ++i) {
                    marked += text[i].isSpace() ? 0 : 1;
                }
            }
        }
        if (letters == 0 || marked <= ALL_NEW * letters) {
            out.insert(out.end(), own.begin(), own.end());
        }
        begin = end + 1;
    }
    return out;
}

/// The words of a line, sorted
std::vector<QStringView> sortedWords(const QString& line) {
    std::vector<QStringView> words;
    for (const Token& t: tokensOf(line)) {
        if (!t.space) {
            words.push_back(QStringView(line).mid(t.start, t.length));
        }
    }
    std::sort(words.begin(), words.end());
    return words;
}
/// How much of two lines is the same: 0 to 1, by the letters of their words
double likeness(const std::vector<QStringView>& a, const std::vector<QStringView>& b) {
    qsizetype all = 0, common = 0;
    for (const auto& w: a) {
        all += w.size();
    }
    for (const auto& w: b) {
        all += w.size();
    }
    for (auto i = a.begin(), j = b.begin(); i != a.end() && j != b.end();) {
        if (*i == *j) {
            common += 2 * i->size();
            ++i;
            ++j;
        } else if (*i < *j) {
            ++i;
        } else {
            ++j;
        }
    }
    return all == 0 ? 0 : static_cast<double>(common) / static_cast<double>(all);
}
}  // namespace

std::vector<Hunk> lines(std::string_view before, std::string_view after) {
    if (before == after) {
        return {};
    }
    std::string a, b;
    a.reserve(before.size() + 1);
    b.reserve(after.size() + 1);
    a.append(before).append("\n");  // (the last line is one like the others)
    b.append(after).append("\n");
    return compare(a, b, XDF_HISTOGRAM_DIFF | XDF_INDENT_HEURISTIC);
}

Words words(const QString& before, const QString& after) {
    if (before.isEmpty() || after.isEmpty() || before.size() + after.size() > MOST_LETTERS) {
        return {};
    }
    const std::vector<Token> a = tokensOf(before), b = tokensOf(after);
    std::string aLines = asLines(before, a), bLines = asLines(after, b);
    Words found;
    const auto add = [](std::vector<Range>& to, const QString& text, const std::vector<Token>& tokens, int from, int count) {
        if (count > 0) {
            // A line put in before another one: with its own indentation, not with that of the next line
            const auto same = [&](int i, int j) {
                const Token &x = tokens[static_cast<size_t>(i)], &y = tokens[static_cast<size_t>(j)];
                return QStringView(text).mid(x.start, x.length) == QStringView(text).mid(y.start, y.length);
            };
            const int last = from + count - 1;
            if (from > 0 && count > 1 && tokens[static_cast<size_t>(last)].space && text[tokens[static_cast<size_t>(last) - 1].start] == u'\n' &&
                same(from - 1, last)) {
                --from;
            }
            const Token &first = tokens[static_cast<size_t>(from)], &end = tokens[static_cast<size_t>(from + count - 1)];
            to.push_back({first.start, end.start + end.length - first.start});
        }
    };
    for (const Hunk& h: compare(aLines, bLines, XDF_NEED_MINIMAL)) {
        add(found.before, before, a, h.oldLine, h.oldCount);
        add(found.after, after, b, h.newLine, h.newCount);
    }
    found.before = tidy(before, std::move(found.before));
    found.after = tidy(after, std::move(found.after));
    return found;
}

std::vector<std::pair<int, int>> beside(const QStringList& removed, const QStringList& added) {
    const int n = static_cast<int>(removed.size()), m = static_cast<int>(added.size());
    // Lines that are the same one, changed: the most likeness in all, in their order
    std::vector<std::pair<int, int>> same;
    if (n > 0 && m > 0 && static_cast<qint64>(n) * m <= MOST_PAIRS) {
        std::vector<std::vector<QStringView>> a, b;
        for (const QString& line: removed) {
            a.push_back(sortedWords(line));
        }
        for (const QString& line: added) {
            b.push_back(sortedWords(line));
        }
        const size_t width = static_cast<size_t>(m) + 1;
        std::vector<double> best((static_cast<size_t>(n) + 1) * width, 0), alike(best.size(), 0);
        const auto at = [width](int i, int j) { return static_cast<size_t>(i) * width + static_cast<size_t>(j); };
        for (int i = n - 1; i >= 0; --i) {
            for (int j = m - 1; j >= 0; --j) {
                const double l = likeness(a[static_cast<size_t>(i)], b[static_cast<size_t>(j)]);
                alike[at(i, j)] = l;
                best[at(i, j)] = std::max({best[at(i + 1, j)], best[at(i, j + 1)],
                                           l >= ALIKE ? l + best[at(i + 1, j + 1)] : 0.0});
            }
        }
        for (int i = 0, j = 0; i < n && j < m;) {
            const double l = alike[at(i, j)];
            if (l >= ALIKE && best[at(i, j)] == l + best[at(i + 1, j + 1)]) {
                same.emplace_back(i++, j++);
            } else if (best[at(i, j)] == best[at(i + 1, j)]) {
                ++i;
            } else {
                ++j;
            }
        }
    }
    same.emplace_back(n, m);
    // Between them the others, each beside the next of the other side as long as there is one
    std::vector<std::pair<int, int>> rows;
    int i = 0, j = 0;
    for (const auto& [toI, toJ]: same) {
        while (i < toI || j < toJ) {
            rows.emplace_back(i < toI ? i++ : -1, j < toJ ? j++ : -1);
        }
        if (toI < n) {
            rows.emplace_back(i++, j++);
        }
    }
    return rows;
}

}  // namespace xqt::diff
