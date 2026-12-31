#include "MdCells.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <numeric>
#include <set>
#include <tuple>

#include "MdDocument.h"
#include "MdText.h"

namespace xqt::md::cells {

namespace {
constexpr std::string_view KEY = "<!-- xqt:result";
constexpr std::string_view END = "<!-- /xqt:result -->";

std::string_view trimmed(std::string_view s) {
    const size_t from = s.find_first_not_of(" \t\r\n");
    return from == std::string_view::npos ? std::string_view() : s.substr(from, s.find_last_not_of(" \t\r\n") - from + 1);
}

/// The end of a line without its "\r"
size_t endOfLine(std::string_view text, size_t at) {
    const size_t end = text::lineEnd(text, at);
    return end > at && text[end - 1] == '\r' ? end - 1 : end;
}

std::string withLf(std::string_view s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '\r' || i + 1 == s.size() || s[i + 1] != '\n') {
            out += s[i];
        }
    }
    return out;
}

bool isChecksum(std::string_view s) { return s.size() == 12 && s.find_first_not_of("0123456789abcdef") == std::string_view::npos; }

struct Begin {
    std::string sum;
    std::string ranAs;
    bool good = false;
};
/// A comment that begins an output, or was one
std::optional<Begin> beginOf(std::string_view html) {
    std::string_view s = trimmed(html);
    if (s.substr(0, KEY.size()) != KEY) {
        return std::nullopt;
    }
    Begin out;
    // "<!-- xqt:result SUM -->", "<!-- xqt:result SUM ran=SUM -->", to the letter
    constexpr std::string_view RAN = " ran=", CLOSE = " -->";
    s.remove_prefix(KEY.size());
    if (s.size() < 1 + 12 + CLOSE.size() || s[0] != ' ' || s.substr(s.size() - CLOSE.size()) != CLOSE) {
        return out;
    }
    s = s.substr(1, s.size() - 1 - CLOSE.size());
    out.sum = std::string(s.substr(0, 12));
    s.remove_prefix(12);
    out.good = isChecksum(out.sum);
    if (!s.empty()) {
        out.good = out.good && s.substr(0, RAN.size()) == RAN && isChecksum(s.substr(RAN.size()));
        out.ranAs = out.good ? std::string(s.substr(RAN.size())) : std::string();
    }
    return out;
}

/// Its fences and code, if it is a cell
std::optional<Cell> cellAt(std::string_view text, const Block& block, const BlockSpan& span) {
    using namespace text;
    if (block.kind != BlockKind::CodeBlock || !block.fenced || (block.language != "calc" && block.language != "js")) {
        return std::nullopt;
    }
    const std::string_view first = lineAt(text, span.begin);
    const std::string fence = fenceOf(first);
    if (fence.empty() || span.end <= span.begin) {
        return std::nullopt;
    }
    size_t last = lineStart(text, span.end - 1);
    if (text[span.end - 1] != '\n' || last >= span.end) {
        last = lineStart(text, span.end);
    }
    if (last <= span.begin || !closesFence(lineAt(text, last), fence)) {
        return std::nullopt;  // (still being typed)
    }
    Cell c;
    c.language = block.language;
    c.begin = span.begin;
    c.end = endOfLine(text, last);
    c.codeBegin = nextLine(text, span.begin);
    c.codeEnd = last;
    const size_t indent = first.find_first_not_of(' ');
    for (size_t l = c.codeBegin; l < c.codeEnd; l = nextLine(text, l)) {
        std::string_view line = lineAt(text, l);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        const size_t spaces = std::min(line.find_first_not_of(' '), line.size());
        line.remove_prefix(std::min(indent, spaces));
        c.code.append(line).append("\n");
    }
    return c;
}
}  // namespace

bool mayContain(std::string_view text) {
    for (const char* fence: {"```", "~~~"}) {
        for (size_t at = 0; (at = text.find(fence, at)) != std::string_view::npos;) {
            at = text.find_first_not_of(fence[0], at);
            if (at == std::string_view::npos) {
                break;
            }
            at = std::min(text.find_first_not_of(" \t", at), text.size());
            if (text.substr(at, 4) == "calc" || text.substr(at, 2) == "js") {
                return true;
            }
        }
    }
    return false;
}

std::string checksum(std::string_view text) {
    // (FNV-1a, 64 bits: it tells a changed text, it keeps no secret)
    uint64_t h = 14695981039346656037ULL;
    const auto add = [&h](char c) { h = (h ^ static_cast<unsigned char>(c)) * 1099511628211ULL; };
    size_t empty = 0;
    bool any = false;
    for (size_t l = 0; l < text.size(); l = text::nextLine(text, l)) {
        const std::string_view line = text::lineAt(text, l);
        const size_t last = line.find_last_not_of(" \t\r");
        if (last == std::string_view::npos) {
            ++empty;
            continue;
        }
        for (; any && empty > 0; --empty) {
            add('\n');
        }
        empty = 0;
        any = true;
        for (const char c: line.substr(0, last + 1)) {
            add(c);
        }
        add('\n');
    }
    char out[17];
    std::snprintf(out, sizeof out, "%016llx", static_cast<unsigned long long>(h));
    return std::string(out + 4);
}

std::vector<Cell> find(std::string_view text) {
    std::vector<Cell> cells;
    if (!mayContain(text) || isPlain(text)) {
        return cells;
    }
    const Document doc = parse(text);
    const auto spans = topLevelSpans(text, doc);
    const auto& blocks = doc.root.children;
    // The comments, as blocks of the text itself: not an example of one in a code block
    const auto markOf = [&](size_t i) -> std::string_view {
        return blocks[i].kind == BlockKind::Html && !blocks[i].known ? trimmed(text.substr(spans[i].begin, spans[i].end - spans[i].begin)) :
                                                                      std::string_view();
    };
    bool looking = false;  // for the output of the last cell
    for (size_t i = 0; i < blocks.size() && i < spans.size(); ++i) {
        if (auto cell = cellAt(text, blocks[i], spans[i])) {
            cells.push_back(std::move(*cell));
            looking = true;
            continue;
        }
        const auto begin = looking ? beginOf(markOf(i)) : std::nullopt;
        if (!begin) {
            continue;
        }
        looking = false;  // (one that comes after it is of no cell)
        Cell& c = cells.back();
        c.output = Cell::Output::Changed;
        c.outputBegin = spans[i].begin;
        c.outputEnd = endOfLine(text, spans[i].begin);
        const size_t from = text::nextLine(text, spans[i].begin);
        for (size_t j = i + 1; j < blocks.size() && j < spans.size(); ++j) {
            const std::string_view mark = markOf(j);
            if (beginOf(mark) || cellAt(text, blocks[j], spans[j])) {
                break;  // (its end is lost)
            }
            if (mark == END) {
                c.ended = true;
                c.outputEnd = endOfLine(text, spans[j].begin);
                const std::string_view between = text.substr(from, spans[j].begin - from);
                c.body = withLf(trimmed(between));
                if (begin->good && checksum(between) == begin->sum) {
                    c.output = Cell::Output::Ours;
                    c.ranAs = begin->ranAs;
                }
                break;
            }
        }
    }
    return cells;
}

std::optional<Replacement> write(std::string_view text, const Cell& cell, const std::string& body, const std::string& ranAs) {
    using Output = Cell::Output;
    if (cell.output == Output::Changed || (cell.output == Output::None && body.empty())) {
        return std::nullopt;
    }
    const auto replace = [&](size_t from, size_t to, std::string with) -> std::optional<Replacement> {
        std::string now(text.substr(from, to - from));
        return now == with ? std::nullopt : std::optional(Replacement{from, std::move(now), std::move(with)});
    };
    if (body.empty()) {
        // With the empty lines between the cell and it, if nothing else is there
        const bool below = trimmed(text.substr(cell.end, cell.outputBegin - cell.end)).empty();
        return replace(below ? cell.end : cell.outputBegin, cell.outputEnd, "");
    }
    if (cell.output == Output::Ours && cell.body == body && cell.ranAs == ranAs) {
        return std::nullopt;
    }
    const size_t lineEnd = text::lineEnd(text, cell.begin);
    const std::string nl = lineEnd > 0 && lineEnd < text.size() && text[lineEnd - 1] == '\r' ? "\r\n" : "\n";
    std::string block = std::string(KEY) + " " + checksum(body) + (ranAs.empty() ? "" : " ran=" + ranAs) + " -->" + nl + nl;
    for (const char c: body) {
        block += c == '\n' ? nl : std::string(1, c);
    }
    block += nl + nl + std::string(END);
    if (cell.output == Output::Ours) {
        return replace(cell.outputBegin, cell.outputEnd, block);
    }
    // Below the cell, apart from what follows
    const size_t next = text::nextLine(text, cell.end);
    const bool apart = next >= text.size() || text::blank(text::lineAt(text, next));
    return replace(cell.end, cell.end, nl + nl + block + (apart ? "" : nl));
}

bool isDigitsLine(std::string_view line) {
    std::string s;
    for (const char c: line.substr(0, line.find('#'))) {
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') {
            s += c;
        }
    }
    return s.starts_with("digits(") && s.ends_with(")") && s.find('=') == std::string::npos;
}

std::optional<int> digitsOf(const std::vector<Cell>& cells, size_t index) {
    std::optional<int> out;
    for (size_t c = 0; c <= index && c < cells.size(); ++c) {
        const std::string_view code = cells[c].code;
        for (size_t l = 0; cells[c].language == "calc" && l < code.size(); l = text::nextLine(code, l)) {
            const std::string_view line = text::lineAt(code, l);
            if (!isDigitsLine(line)) {
                continue;
            }
            const size_t from = line.find_first_of("0123456789");
            if (from != std::string_view::npos) {
                int n = 0;
                for (size_t i = from; i < line.size() && line[i] >= '0' && line[i] <= '9' && n < 100; ++i) {
                    n = 10 * n + (line[i] - '0');
                }
                out = n <= 10 ? n : out;
            }
        }
    }
    return out;
}

std::optional<Replacement> setDigits(std::string_view text, size_t place, int decimals) {
    const std::vector<Cell> cells = find(text);
    const std::string with = "digits(" + std::to_string(decimals) + ")";
    const Cell* first = nullptr;
    std::optional<Replacement> last;
    for (const Cell& c: cells) {
        if (c.begin > place) {
            break;
        }
        if (c.language != "calc") {
            continue;
        }
        first = first ? first : &c;
        for (size_t l = c.codeBegin; l < c.codeEnd; l = text::nextLine(text, l)) {
            const std::string_view line = text::lineAt(text, l);
            if (isDigitsLine(line)) {
                const size_t from = line.find("digits"), to = line.find(')', from) + 1;
                last = Replacement{l + from, std::string(line.substr(from, to - from)), with};
            }
        }
    }
    if (last) {
        return last->removed == last->inserted ? std::nullopt : last;
    }
    return first ? std::optional(Replacement{first->codeBegin, "", with + "\n"}) : std::nullopt;
}

namespace {
std::string withoutDigitsLines(const std::string& code) {
    if (code.find("digits") == std::string::npos) {
        return code;
    }
    std::string out;
    for (size_t l = 0; l < code.size(); l = text::nextLine(code, l)) {
        if (!isDigitsLine(text::lineAt(code, l))) {
            out += code.substr(l, text::nextLine(code, l) - l);
        }
    }
    return out;
}
}  // namespace

std::string sourceSum(const std::vector<Cell>& cells, size_t index) {
    const auto wordAt = [](std::string_view s, size_t i) {
        const auto part = [](char c) { return c == '_' || (c & 0x80) != 0 || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); };
        size_t end = i;
        while (end < s.size() && part(s[end])) {
            ++end;
        }
        return s.substr(i, end - i);
    };
    std::set<std::string_view> used;
    std::string all;
    for (size_t c = 0; c <= index && c < cells.size(); ++c) {
        if (cells[c].language != "js") {
            continue;
        }
        const std::string_view code = cells[c].code;
        for (size_t i = 0; i < code.size();) {
            const std::string_view word = wordAt(code, i);
            if (!word.empty()) {
                used.insert(word);
            }
            i += std::max<size_t>(1, word.size());
        }
        all += cells[c].code + "\n// ---\n";
    }
    std::string above;
    bool needed = false;
    for (size_t c = 0; c < index && c < cells.size(); ++c) {
        if (cells[c].language != "calc") {
            continue;
        }
        above += withoutDigitsLines(cells[c].code) + "\n# ---\n";
        const std::string_view code = cells[c].code;
        for (size_t l = 0; l < code.size(); l = text::nextLine(code, l)) {
            const std::string_view line = trimmed(text::lineAt(code, l));
            const std::string_view name = wordAt(line, 0);
            needed = needed || (!name.empty() && line.find('=') != std::string_view::npos && used.contains(name));
        }
    }
    return checksum(needed ? above + all : all);
}

bool outdated(const std::vector<Cell>& cells, size_t index) {
    return index < cells.size() && cells[index].language == "js" && cells[index].output == Cell::Output::Ours && cells[index].ranAs != sourceSum(cells, index);
}

std::vector<std::string> pictures(const Cell& cell) {
    std::vector<std::string> out;
    const std::string_view body = cell.body;
    for (size_t l = 0; l < body.size(); l = text::nextLine(body, l)) {
        const std::string_view line = trimmed(text::lineAt(body, l));
        const size_t link = line.rfind("](");
        if (line.starts_with("![") && line.ends_with(")") && link != std::string_view::npos) {
            const std::string_view to = line.substr(link + 2, line.size() - link - 3);
            if (!to.empty() && to.find_first_of(" \t") == std::string_view::npos) {
                out.emplace_back(to);
            }
        }
    }
    return out;
}

EditSet release(std::string_view text, const Cell& cell) {
    EditSet out;
    if (cell.output != Cell::Output::Changed) {
        return out;
    }
    const auto line = [&](size_t from) {
        const size_t to = text::nextLine(text, from);
        out.push_back({from, std::string(text.substr(from, to - from)), ""});
    };
    line(cell.outputBegin);
    if (cell.ended) {
        line(text::lineStart(text, cell.outputEnd));
    }
    return out;
}

std::vector<size_t> readingOrder(const std::vector<Spot>& spots) {
    std::vector<size_t> out(spots.size());
    std::iota(out.begin(), out.end(), size_t{0});
    std::stable_sort(out.begin(), out.end(), [&](size_t a, size_t b) { return std::tie(spots[a].page, spots[a].y) < std::tie(spots[b].page, spots[b].y); });
    for (size_t from = 0; from < out.size();) {
        const Spot& first = spots[out[from]];
        size_t to = from + 1;
        while (to < out.size() && spots[out[to]].page == first.page && spots[out[to]].y <= first.y + ROW) {
            ++to;
        }
        std::stable_sort(out.begin() + static_cast<std::ptrdiff_t>(from), out.begin() + static_cast<std::ptrdiff_t>(to),
                         [&](size_t a, size_t b) { return spots[a].x < spots[b].x; });
        from = to;
    }
    return out;
}

std::optional<size_t> at(const std::vector<Cell>& cells, size_t place) {
    for (size_t i = 0; i < cells.size(); ++i) {
        const Cell& c = cells[i];
        if ((place >= c.begin && place <= c.end) || (c.output != Cell::Output::None && place >= c.outputBegin && place <= c.outputEnd)) {
            return i;
        }
    }
    return std::nullopt;
}

int lineOf(std::string_view text, const Cell& cell, size_t place) {
    const std::string_view before = text.substr(cell.codeBegin, std::clamp(place, cell.codeBegin, cell.codeEnd) - cell.codeBegin);
    const int line = static_cast<int>(std::count(before.begin(), before.end(), '\n'));
    const std::string_view all = text.substr(cell.codeBegin, cell.codeEnd - cell.codeBegin);
    return std::min(line, std::max(0, static_cast<int>(std::count(all.begin(), all.end(), '\n')) - 1));
}

format::Edit insertLines(std::string_view text, size_t place, const std::vector<std::string>& lines) {
    place = std::min(place, text.size());
    std::string all;
    for (const std::string& line: lines) {
        all += line + "\n";
    }
    const auto edit = [](size_t from, size_t to, std::string with, size_t cursor) {
        return format::Edit{from, to, std::move(with), from + cursor, from + cursor};
    };
    const std::vector<Cell> cells = find(text);
    const auto here = at(cells, place);
    size_t below = place;  // (a new cell's place is after this)
    if (here && cells[*here].language == "calc" && place <= cells[*here].end) {
        const Cell& c = cells[*here];
        if (place < c.codeBegin) {
            return edit(c.codeBegin, c.codeBegin, all, all.size() - 1);
        }
        if (place >= c.codeEnd) {
            return edit(c.codeEnd, c.codeEnd, all, all.size() - 1);
        }
        const size_t line = text::lineStart(text, place), next = text::nextLine(text, place);
        // (an empty line: in its place)
        const size_t from = text::blank(text::lineAt(text, line)) ? line : next;
        return edit(from, next, all, all.size() - 1);
    }
    if (here) {
        below = cells[*here].output != Cell::Output::None ? std::max(cells[*here].end, cells[*here].outputEnd) : cells[*here].end;
    } else {
        // Below the whole block: not in the middle of a table or a list
        for (const BlockSpan& s: topLevelSpans(text, parse(text))) {
            if (s.begin <= place && place < s.end) {
                below = std::max(place, s.end > s.begin && text[s.end - 1] == '\n' ? s.end - 1 : s.end);
                break;
            }
        }
    }
    const size_t line = text::lineStart(text, below);
    const std::string cell = "```calc\n" + all + "```";
    if (text::blank(text::lineAt(text, line)) && !here) {
        // On an empty line: in its place, apart from what is around it
        const size_t end = text::lineEnd(text, below), next = text::nextLine(text, below);
        const bool gapBefore = line == 0 || text::blank(text::lineAt(text, text::lineStart(text, line - 1)));
        const bool gapAfter = next >= text.size() || text::blank(text::lineAt(text, next));
        const std::string before = gapBefore ? "" : "\n";
        return edit(line, end, before + cell + (gapAfter ? "" : "\n"), before.size() + 8 + all.size() - 1);
    }
    const size_t end = text::lineEnd(text, below), next = text::nextLine(text, below);
    const bool gapAfter = next >= text.size() || text::blank(text::lineAt(text, next));
    return edit(end, end, "\n\n" + cell + (gapAfter ? "" : "\n"), 2 + 8 + all.size() - 1);
}

}  // namespace xqt::md::cells
