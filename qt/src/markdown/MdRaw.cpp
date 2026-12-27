#include "MdRaw.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <optional>

#include "MdText.h"

namespace xqt::md::raw {

namespace {
using namespace text;

constexpr std::string_view FENCE = " fence=";
constexpr std::string_view END = " -->";

// As the code blocks' colours (MdHighlight: GitHub's light theme), on the white page
constexpr Color TEXT(0x00, 0x00, 0x00);
constexpr Color HEADING(0x05, 0x50, 0xae);
constexpr Color LINK(0x1a, 0x5f, 0xd8);
constexpr Color CODE(0x95, 0x38, 0x00);
constexpr Color MATH(0x82, 0x50, 0xdf);
constexpr Color MUTED(0x57, 0x60, 0x6a);
constexpr Color MARK(0x6e, 0x77, 0x81);

/// A fenced code block that is open: its fence ("```") and its language ("" if it has none).
struct Fence {
    std::string marks;
    std::string language;
};

/// The first word of a fence's info, as far as it can be in a comment.
std::string languageOf(std::string_view info) {
    std::string word;
    for (const char c: info.substr(std::min(info.size(), info.find_first_not_of(" \t")))) {
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '+' && c != '#' && c != '_' && c != '.' && c != '-') {
            break;
        }
        word += c;
    }
    return word.find("--") == std::string::npos ? word : std::string();
}

/// A line without its indentation and quote marks; `items`: without the marks of list items, too (a fence can be in
/// them).
std::string_view inside(std::string_view line, bool items) {
    for (;;) {
        line.remove_prefix(std::min(line.size(), line.find_first_not_of(" \t>")));
        if (!items || line.empty()) {
            return line;
        }
        size_t n = line[0] == '-' || line[0] == '*' || line[0] == '+' ? 1 : line.find_first_not_of("0123456789");
        if (n == std::string_view::npos || n == 0) {
            return line;
        }
        if (std::isdigit(static_cast<unsigned char>(line[0]))) {
            if (line[n] != '.' && line[n] != ')') {
                return line;
            }
            ++n;
        }
        if (n >= line.size() || (line[n] != ' ' && line[n] != '\t')) {
            return line;
        }
        line.remove_prefix(n);
    }
}

std::optional<Fence> opens(std::string_view line) {
    line = inside(line, true);
    Fence f{fenceOf(line), {}};
    const std::string_view info = line.substr(std::min(line.size(), f.marks.size()));
    if (f.marks.empty() || (f.marks[0] == '`' && info.find('`') != std::string_view::npos)) {
        return std::nullopt;
    }
    f.language = languageOf(info);
    return f;
}

/// The code block the slice goes on with from the page before.
std::optional<Fence> carried(std::string_view slice) {
    const std::string_view line = lineAt(slice, 0);
    const size_t at = line.find(FENCE);
    if (line.substr(0, CONTINUATION.size()) != CONTINUATION || at == std::string_view::npos) {
        return std::nullopt;
    }
    const std::string_view fence = line.substr(at + FENCE.size(), line.size() - at - FENCE.size() - END.size());
    return opens(fence);
}

/// Where that code ends: the line that closes it (`closing`: its start), or the end of the slice.
size_t carriedEnd(std::string_view slice, const Fence& fence, size_t& closing) {
    for (size_t at = nextLine(slice, 0); at < slice.size(); at = nextLine(slice, at)) {
        if (closesFence(inside(lineAt(slice, at), false), fence.marks)) {
            closing = at;
            return nextLine(slice, at);
        }
    }
    closing = slice.size();
    return slice.size();
}

void blank(std::string& s, size_t from, size_t to) {
    for (size_t i = from; i < to && i < s.size(); ++i) {
        if (s[i] != '\n') {
            s[i] = ' ';
        }
    }
}

/// The end of the front matter ("---" and its lines at the start of the file; 0: none).
size_t frontMatterEnd(std::string_view slice) {
    const size_t start = nextLine(slice, 0);
    if (lineAt(slice, 0) != MARKER || start >= slice.size() || lineAt(slice, start) != "---") {
        return 0;
    }
    for (size_t at = nextLine(slice, start); at < slice.size(); at = nextLine(slice, at)) {
        if (const auto line = lineAt(slice, at); line == "---" || line == "...") {
            return nextLine(slice, at);
        }
    }
    return 0;
}

/// The end of a link's "(address "title")" that begins at `at` (npos: it does not end in its paragraph).
size_t targetEnd(std::string_view s, size_t at) {
    int depth = 0;
    char quote = 0;
    for (size_t i = at; i < s.size(); ++i) {
        const char c = s[i];
        if (c == '\\') {
            ++i;
        } else if (c == '\n' && afterIndent(lineAt(s, i + 1)).empty()) {
            break;
        } else if (quote) {
            quote = c == quote ? 0 : quote;
        } else if (c == '<' && i == at + 1) {
            quote = '>';
        } else if ((c == '"' || c == '\'') && (s[i - 1] == ' ' || s[i - 1] == '\t' || s[i - 1] == '\n')) {
            quote = c;
        } else if (c == '(') {
            ++depth;
        } else if (c == ')' && --depth == 0) {
            return i + 1;
        }
    }
    return std::string_view::npos;
}

/// A link's text [begin, end) with the link's marks around it, its address among them.
std::pair<size_t, size_t> wholeLink(std::string_view s, size_t begin, size_t end, bool wiki) {
    if (wiki) {
        const size_t open = s.rfind("[[", begin);
        const size_t close = s.find("]]", end);
        return open == std::string_view::npos || close == std::string_view::npos ? std::pair(begin, end)
                                                                                 : std::pair(open, close + 2);
    }
    if (begin > 0 && s[begin - 1] == '<' && end < s.size() && s[end] == '>') {
        return {begin - 1, end + 1};
    }
    // (between the brackets and the text: marks of its formatting only)
    constexpr std::string_view FORMAT = "*_~`\\";
    size_t open = begin;
    while (open > 0 && FORMAT.find(s[open - 1]) != std::string_view::npos) {
        --open;
    }
    size_t close = end;
    while (close < s.size() && FORMAT.find(s[close]) != std::string_view::npos) {
        ++close;
    }
    if (open == 0 || s[open - 1] != '[' || close >= s.size() || s[close] != ']') {
        return {begin, end};
    }
    ++close;
    size_t to = std::string_view::npos;
    if (close < s.size() && s[close] == '(') {
        to = targetEnd(s, close);
    } else if (close < s.size() && s[close] == '[') {
        to = lineAt(s, close).find(']');
        to = to == std::string_view::npos ? to : close + to + 1;
    }
    return {open - 1, to == std::string_view::npos ? close : to};
}

class Drawer {
public:
    explicit Drawer(std::string_view slice): slice(slice) {}

    Drawn run() {
        std::string markdown = asMarkdown(slice);
        if (const auto fence = carried(slice)) {
            size_t closing = 0;
            carriedEnd(slice, *fence, closing);
            code({{nextLine(slice, 0), closing}}, fence->language);
        }
        if (const size_t end = frontMatterEnd(slice)) {
            const size_t from = nextLine(slice, nextLine(slice, 0));
            code({{from, lineStart(slice, end - 1)}}, "yaml");
            blank(markdown, 0, end);
        }
        const Document doc = parse(markdown);
        block(doc.root, false);
        Drawn drawn;
        drawn.links = doc.links;
        drawn.wikiLinks = doc.wikiLinks;
        for (const auto& [link, text]: linkTexts) {
            const auto k = static_cast<size_t>(link);
            const auto [from, to] = wholeLink(markdown, text.first, text.second, k < doc.wikiLinks.size() && doc.wikiLinks[k]);
            drawn.places.push_back({from, to, link});
        }
        definitions(markdown, drawn);
        std::sort(spans.begin(), spans.end(), [](const Span& a, const Span& b) { return a.begin < b.begin; });
        // What is no text is Markdown's marks: dimmed. The marker line is not shown.
        std::vector<CodeSpan>& out = drawn.colours;
        size_t at = nextLine(slice, 0);
        const auto marks = [&](size_t to) {
            const size_t first = slice.substr(0, to).find_first_not_of(" \t\r\n", at);
            if (first != std::string_view::npos && at < to) {
                add(out, first, to, {MARK, false, false});
            }
        };
        for (const Span& s: spans) {
            if (s.end <= at) {
                continue;
            }
            const size_t begin = std::max(s.begin, at);
            marks(begin);
            if (s.look.color != TEXT || s.look.bold || s.look.italic) {
                add(out, begin, s.end, s.look);
            }
            at = s.end;
        }
        marks(slice.size());
        return drawn;
    }

private:
    struct Look {
        Color color = TEXT;
        bool bold = false;
        bool italic = false;
    };
    struct Span {
        size_t begin;
        size_t end;
        Look look;
    };
    using Ranges = std::vector<std::pair<size_t, size_t>>;

    static void add(std::vector<CodeSpan>& out, size_t from, size_t to, const Look& look) {
        out.push_back({static_cast<int>(from), static_cast<int>(to - from), look.color, look.bold, look.italic});
    }

    /// Code in its language's colours: the ranges of the slice it is in, in order.
    void code(const Ranges& ranges, const std::string& language) {
        std::string text;
        for (const auto& [from, to]: ranges) {
            text += slice.substr(from, to - from);
        }
        const auto colors = highlight(text, language);
        size_t start = 0;  // (of the range, in the text)
        for (const auto& [from, to]: ranges) {
            const size_t end = start + (to - from);
            size_t at = start;
            for (const CodeSpan& c: colors) {
                const size_t a = std::max(static_cast<size_t>(c.start), at);
                const size_t b = std::min(static_cast<size_t>(c.start + c.length), end);
                if (a >= b) {
                    continue;
                }
                shown(from + at - start, from + a - start, {});
                shown(from + a - start, from + b - start, {c.color, c.bold, c.italic});
                at = b;
            }
            shown(from + at - start, to, {});
            start = end;
        }
    }

    void shown(size_t from, size_t to, const Look& look) {
        if (from < to) {
            spans.push_back({from, to, look});
        }
    }

    /// The lines "[name]: address": no text of the parsed Markdown is in them.
    void definitions(std::string_view markdown, Drawn& drawn) {
        for (size_t at = nextLine(markdown, 0); at < markdown.size(); at = nextLine(markdown, at)) {
            const std::string_view line = lineAt(markdown, at);
            const std::string_view s = afterIndent(line);
            const size_t colon = s.find("]:");
            if (s.size() < 2 || s[0] != '[' || s[1] == '^' || colon == std::string_view::npos || colon < 2) {
                continue;
            }
            const size_t from = s.find_first_not_of(" \t", colon + 2);
            if (from == std::string_view::npos ||
                std::any_of(spans.begin(), spans.end(),
                            [&](const Span& p) { return p.begin < at + line.size() && p.end > at; })) {
                continue;
            }
            std::string_view address = s.substr(from, s.find_first_of(" \t", from) - from);
            const size_t begin = at + (line.size() - s.size()) + from;
            shown(begin, begin + address.size(), {LINK, false, false});
            drawn.places.push_back({begin, begin + address.size(), static_cast<int>(drawn.links.size())});
            if (address.size() > 2 && address.front() == '<' && address.back() == '>') {
                address = address.substr(1, address.size() - 2);
            }
            drawn.links.emplace_back(address);
            drawn.wikiLinks.push_back(false);
        }
    }

    void block(const Block& b, bool heading) {
        heading = heading || b.kind == BlockKind::Heading;
        if (b.kind == BlockKind::CodeBlock) {
            Ranges ranges;
            for (const Run& r: b.runs) {
                if (r.source != NO_SOURCE && r.sourceLength == r.text.size() && r.sourceLength > 0) {
                    ranges.emplace_back(r.source, r.source + r.sourceLength);
                }
            }
            code(ranges, b.language);
            return;
        }
        for (const Run& r: b.runs) {
            if (r.source == NO_SOURCE || r.sourceLength == 0) {
                continue;
            }
            if ((r.flags & Link) && !(r.flags & Image) && r.link >= 0) {
                const size_t end = r.source + r.sourceLength;
                const auto [it, added] = linkTexts.try_emplace(r.link, r.source, end);
                it->second = {std::min(it->second.first, r.source), std::max(it->second.second, end)};
            }
            Look look;
            look.color = b.kind == BlockKind::Html || (r.flags & (Html | Strike)) ? MUTED
                         : r.flags & Math                                          ? MATH
                         : r.flags & Code                                          ? CODE
                         : r.flags & (Link | Image)                                ? LINK
                         : heading                                                 ? HEADING
                                                                                   : TEXT;
            look.bold = heading || (r.flags & Strong) || b.kind == BlockKind::TableHeaderCell;
            look.italic = r.flags & Emphasis;
            shown(r.source, r.source + r.sourceLength, look);
        }
        for (const Block& child: b.children) {
            block(child, heading);
        }
    }

    std::string_view slice;
    std::vector<Span> spans;
    std::map<int, std::pair<size_t, size_t>> linkTexts;  ///< per link: from its first to its last text
};
}  // namespace

bool isRaw(std::string_view slice) {
    const std::string_view line = lineAt(slice, 0);
    if (line == MARKER) {
        return true;
    }
    if (line.size() < CONTINUATION.size() + END.size() || line.substr(0, CONTINUATION.size()) != CONTINUATION ||
        line.substr(line.size() - END.size()) != END) {
        return false;
    }
    const std::string_view between = line.substr(CONTINUATION.size(), line.size() - CONTINUATION.size() - END.size());
    return between.empty() || between.substr(0, FENCE.size()) == FENCE;
}

std::string continuation(std::string_view slice) {
    std::optional<Fence> open = carried(slice);
    for (size_t at = nextLine(slice, 0); at < slice.size(); at = nextLine(slice, at)) {
        const std::string_view line = lineAt(slice, at);
        if (!open) {
            open = opens(line);
        } else if (closesFence(inside(line, false), open->marks)) {
            open.reset();
        }
    }
    std::string marker(CONTINUATION);
    if (open) {
        marker += std::string(FENCE) + open->marks + open->language;
    }
    return marker + std::string(END) + "\n";
}

std::string asMarkdown(std::string_view slice) {
    std::string out(slice);
    if (!isRaw(slice)) {
        return out;
    }
    size_t end = nextLine(slice, 0);
    if (const auto fence = carried(slice)) {
        size_t closing = 0;
        end = carriedEnd(slice, *fence, closing);
    }
    blank(out, 0, end);
    return out;
}

Document parseContent(std::string_view source) { return isRaw(source) ? parse(asMarkdown(source)) : parse(source); }

Drawn drawn(std::string_view slice) { return isRaw(slice) ? Drawer(slice).run() : Drawn(); }

}  // namespace xqt::md::raw
