#include "MdObsidian.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <optional>
#include <utility>

#include "MdText.h"

namespace xqt::md::obsidian {

namespace {
using namespace text;

constexpr std::string_view HARD_BREAK = "\xe2\x80\xa8";

bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

std::string lower(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(c < 0x80 ? std::tolower(c) : c); });
    return out;
}

std::string_view trimmed(std::string_view s) {
    while (!s.empty() && isSpace(s.front())) {
        s.remove_prefix(1);
    }
    while (!s.empty() && isSpace(s.back())) {
        s.remove_suffix(1);
    }
    return s;
}

std::string extension(std::string_view name) {
    const size_t dot = name.rfind('.');
    return dot == std::string_view::npos || name.find('/', dot) != std::string_view::npos ? std::string() : lower(name.substr(dot + 1));
}

bool oneOf(std::string_view s, std::initializer_list<std::string_view> list) {
    return std::find(list.begin(), list.end(), s) != list.end();
}

bool isMedia(const std::string& ext) {
    return oneOf(ext, {"mp3", "wav", "m4a", "ogg", "3gp", "flac", "mp4", "webm", "ogv", "mov", "mkv", "canvas", "base", "excalidraw"});
}

/// "200" or "200x100" (pixels); false: no size.
bool readSize(std::string_view s, int& width, int& height) {
    s = trimmed(s);
    const size_t x = s.find('x');
    const std::string_view w = s.substr(0, x);
    const std::string_view h = x == std::string_view::npos ? std::string_view() : s.substr(x + 1);
    const auto number = [](std::string_view n) {
        return !n.empty() && n.size() <= 5 && std::all_of(n.begin(), n.end(), [](char c) { return c >= '0' && c <= '9'; });
    };
    if (!number(w) || (x != std::string_view::npos && !number(h))) {
        return false;
    }
    width = std::atoi(std::string(w).c_str());
    height = h.empty() ? 0 : std::atoi(std::string(h).c_str());
    return width > 0;
}

/// A run whose text is the source as it is: what is looked for is in those.
bool isSource(const Run& r, std::string_view source) {
    return r.source != NO_SOURCE && r.sourceLength == r.text.size() && r.source + r.sourceLength <= source.size() &&
           !(r.flags & (Code | Math | Html | Image)) && source.compare(r.source, r.sourceLength, r.text) == 0;
}

bool isBreak(const Run& r) { return r.source == NO_SOURCE && (r.text == " " || r.text == HARD_BREAK); }

/// Part [from, to) of a run.
Run part(const Run& r, size_t from, size_t to) {
    Run p = r;
    p.text = r.text.substr(from, to - from);
    p.source = r.source + from;
    p.sourceLength = to - from;
    return p;
}

class Resolver {
public:
    Resolver(Document& doc, std::string_view source, bool vault): doc(doc), source(source), vault(vault) {}

    void run() {
        // (at the top a hidden block stays, as one that is not drawn: the blocks tell where the source is split)
        for (Block& b: doc.root.children) {
            if (walk(b)) {
                b.kind = BlockKind::FrontMatter;
                b.children.clear();
            }
        }
    }

private:
    /// Read a block; true: nothing of it is to be seen (it is in a comment, or only the id of a block).
    bool walk(Block& b) {
        const bool inside = comment;
        bool hidden = false;
        if (b.kind == BlockKind::CodeBlock || b.kind == BlockKind::Html || b.kind == BlockKind::Rule) {
            if (!inside) {
                return false;
            }
            b.runs.clear();
            return true;
        }
        if (!b.runs.empty()) {
            b.runs = inlines(b.runs);
            if (vault) {
                dropId(b.runs);
            }
            hidden = b.runs.empty();
        }
        if (!b.children.empty()) {
            const bool cells = b.kind == BlockKind::Table || b.kind == BlockKind::TableHead || b.kind == BlockKind::TableBody ||
                               b.kind == BlockKind::TableRow;
            size_t gone = 0;
            for (Block& c: b.children) {
                const bool away = walk(c);
                gone += away;
                if (away && !cells) {  // (a table keeps its cells)
                    c.kind = BlockKind::FrontMatter;
                    c.children.clear();
                }
            }
            hidden = hidden || (gone == b.children.size() && (inside || b.kind != BlockKind::TableRow));
        } else if (b.runs.empty()) {
            hidden = hidden || inside;
        }
        if (b.kind == BlockKind::Quote && !hidden) {
            callout(b);
        } else if (b.kind == BlockKind::Paragraph) {
            card(b);
        }
        return hidden;
    }

    /// Whether a "==" at `from` of run `k` has its closing one further on, with text between them.
    bool closes(const std::vector<Run>& runs, size_t k, size_t from) const {
        const auto opens = [&](size_t at, const std::string& s) { return at + 2 < s.size() ? !isSpace(s[at + 2]) && s[at + 2] != '=' : k + 1 < runs.size() && !isBreak(runs[k + 1]); };
        if (!opens(from, runs[k].text)) {
            return false;
        }
        for (size_t i = k, at = from + 2; i < runs.size(); ++i, at = 0) {
            if (!isSource(runs[i], source)) {
                continue;
            }
            const std::string& s = runs[i].text;
            for (at = s.find("==", at); at != std::string::npos; at = s.find("==", at + 1)) {
                if (at > 0 ? !isSpace(s[at - 1]) : i > k && !isBreak(runs[i - 1])) {
                    return true;
                }
            }
        }
        return false;
    }

    /// Whether the comment that begins at `from` of run `k` ends in the same block.
    bool ends(const std::vector<Run>& runs, size_t k, size_t from) const {
        for (size_t i = k; i < runs.size(); ++i) {
            if (isSource(runs[i], source) && runs[i].text.find("%%", i == k ? from + 2 : 0) != std::string::npos) {
                return true;
            }
        }
        return false;
    }

    std::vector<Run> inlines(const std::vector<Run>& runs) {
        std::vector<Run> out;
        bool marked = false;
        size_t skip = 0;  // (the source before it is read: an embed)
        const auto put = [&](Run r) {
            if (!comment) {
                r.flags |= marked ? Highlight : 0U;
                out.push_back(std::move(r));
            }
        };
        for (size_t k = 0; k < runs.size(); ++k) {
            const Run& r = runs[k];
            if (r.source != NO_SOURCE && r.source + r.sourceLength <= skip) {
                continue;
            }
            if (!isSource(r, source)) {
                if (isBreak(r) && k > 0 && !isBreak(runs[k - 1]) && !out.empty() && isBreak(out.back())) {
                    continue;  // (a comment had the line: no empty one in its place)
                }
                Run shown = r;
                if (shown.flags & Image) {
                    pictureSize(shown);
                }
                put(std::move(shown));
                continue;
            }
            const std::string& s = r.text;
            size_t from = r.source < skip ? skip - r.source : 0;
            // (after a "\": md4c begins a text there, and its first character means itself)
            const bool escaped = r.source > 0 && source[r.source - 1] == '\\';
            const auto flush = [&](size_t to) {
                if (to > from) {
                    put(part(r, from, to));
                }
            };
            for (size_t i = escaped ? from + 1 : from; i + 1 < s.size();) {
                if (vault && s[i] == '%' && s[i + 1] == '%' &&
                    (comment || ends(runs, k, i) || (out.empty() && from == i))) {
                    // (one that is not closed in its block goes on over the next ones, if it begins the block)
                    flush(i);
                    comment = !comment;
                    from = i += 2;
                } else if (!comment && s[i] == '=' && s[i + 1] == '=' &&
                           (marked ? i == 0 || !isSpace(s[i - 1]) : (i == 0 || s[i - 1] != '=') && closes(runs, k, i))) {
                    flush(i);
                    marked = !marked;
                    from = i += 2;
                } else if (!comment && s[i] == '!' && source.substr(r.source + i, 3) == "![[") {
                    if (auto e = embed(r, r.source + i)) {
                        flush(i);
                        skip = e->source + e->sourceLength;
                        put(std::move(*e));
                        from = std::min(s.size(), skip - r.source);
                        i = from;
                    } else {
                        ++i;
                    }
                } else {
                    ++i;
                }
            }
            flush(s.size());
        }
        // "![[figure.png]]" on a line of its own between lines of text: as big as it is, on a line of its own here too
        for (size_t i = 0; i < out.size() && out.size() > 1; ++i) {
            Run* before = i > 0 ? &out[i - 1] : nullptr;
            Run* after = i + 1 < out.size() ? &out[i + 1] : nullptr;
            if (!(out[i].flags & Image) || out[i].source == NO_SOURCE || source.substr(out[i].source, 3) != "![[" ||
                (before && !isBreak(*before)) || (after && !isBreak(*after))) {
                continue;
            }
            out[i].imageWidth = out[i].imageWidth > 0 ? out[i].imageWidth : -1;
            for (Run* beside: {before, after}) {
                if (beside) {
                    beside->text = HARD_BREAK;
                }
            }
        }
        // (the line break beside a comment that is gone)
        while (!out.empty() && isBreak(out.back()) && !isBreak(runs.back())) {
            out.pop_back();
        }
        if (out.size() < runs.size()) {
            const auto shown = std::find_if(out.begin(), out.end(), [](const Run& r) { return trimmed(r.text) != "" || (r.flags & Image); });
            out.erase(out.begin(), shown == out.end() ? shown : std::find_if(out.begin(), out.end(), [](const Run& r) { return !isBreak(r); }));
        }
        return out;
    }

    /// "![[target|…]]" at `at` of the source as one run: a picture, or a link to the document.
    std::optional<Run> embed(const Run& around, size_t at) {
        const size_t close = source.find("]]", at + 3);
        if (close == std::string_view::npos || source.substr(at, close - at).find('\n') != std::string_view::npos) {
            return std::nullopt;
        }
        std::string inner(source.substr(at + 3, close - at - 3));
        for (size_t i = inner.find("\\|"); i != std::string::npos; i = inner.find("\\|", i)) {
            inner.erase(i, 1);  // (in a table)
        }
        const size_t bar = inner.find('|');
        const std::string target(trimmed(std::string_view(inner).substr(0, bar)));
        if (target.empty() || target.find("[[") != std::string::npos) {
            return std::nullopt;
        }
        Run r = around;
        r.source = at;
        r.sourceLength = close + 2 - at;
        r.link = static_cast<int>(doc.links.size());
        r.text = bar == std::string::npos ? std::string() : std::string(trimmed(std::string_view(inner).substr(bar + 1)));
        const size_t hash = target.find('#');
        const std::string file = target.substr(0, hash);
        if (isPicture(file)) {
            doc.links.push_back(file);
            r.flags |= Image;
            pictureSize(r);
        } else {
            doc.links.push_back(target);
            r.flags |= Link;
            if (r.text.empty()) {  // "Note › Heading", as Obsidian shows a link to a heading
                r.text = target;
                for (size_t i = r.text.find('#'); i != std::string::npos; i = r.text.find('#', i)) {
                    r.text.replace(i, 1, i == 0 ? "" : " \xe2\x80\xba ");
                }
            }
        }
        doc.wikiLinks.resize(doc.links.size());
        doc.wikiLinks.back() = true;
        return r;
    }

    /// The size at the end of a picture's alt text, "alt|200x100".
    void pictureSize(Run& r) {
        const size_t bar = r.text.rfind('|');
        const std::string_view last = std::string_view(r.text).substr(bar == std::string::npos ? 0 : bar + 1);
        const bool wiki = r.link >= 0 && static_cast<size_t>(r.link) < doc.wikiLinks.size() && doc.wikiLinks[static_cast<size_t>(r.link)];
        const bool embedded = source.substr(r.source, 3) == "![[" || wiki;
        if ((bar == std::string::npos && !embedded) || !readSize(last, r.imageWidth, r.imageHeight)) {
            return;
        }
        r.text.erase(bar == std::string::npos ? 0 : bar);
        if (const auto alt = doc.alts.find(r.link); alt != doc.alts.end() && !alt->second.empty()) {  // (its caption)
            std::string& s = alt->second.back().text;
            s.erase(std::min(s.rfind('|'), s.size()));
            alt->second.back().sourceLength = std::min(alt->second.back().sourceLength, s.size());
        }
    }

    /// The id of a block, "^id" at its end.
    static void dropId(std::vector<Run>& runs) {
        if (runs.empty() || (runs.back().flags & (Code | Math | Html | Image | Link))) {
            return;
        }
        Run& r = runs.back();
        const size_t at = r.text.rfind('^');
        if (at == std::string::npos || at + 1 >= r.text.size() || (at > 0 && !isSpace(r.text[at - 1])) ||
            !std::all_of(r.text.begin() + static_cast<std::ptrdiff_t>(at) + 1, r.text.end(),
                         [](unsigned char c) { return std::isalnum(c) || c == '-'; }) ||
            (at == 0 && runs.size() > 1 && !isBreak(runs[runs.size() - 2]))) {
            return;
        }
        r.text.resize(trimmed(std::string_view(r.text).substr(0, at)).empty() ? 0 : r.text.find_last_not_of(" \t", at - 1) + 1);
        r.sourceLength = std::min(r.sourceLength, r.text.size());
        while (!runs.empty() && (runs.back().text.empty() || isBreak(runs.back()))) {
            runs.pop_back();
        }
    }

    /// A quote that begins with "[!type]": its first line becomes its title.
    void callout(Block& quote) {
        if (quote.children.empty() || quote.children.front().kind != BlockKind::Paragraph || quote.children.front().runs.empty()) {
            return;
        }
        std::vector<Run>& runs = quote.children.front().runs;
        const size_t at = runs.front().source;
        if (at == NO_SOURCE || source.substr(at, 2) != "[!") {
            return;
        }
        const size_t close = source.find_first_of("]\n", at);
        if (close == std::string_view::npos || source[close] != ']' || close == at + 2) {
            return;
        }
        std::string type = lower(trimmed(source.substr(at + 2, close - at - 2)));
        type.erase(std::min(type.find('|'), type.size()));
        size_t text = close + 1;
        if (text < source.size() && (source[text] == '-' || source[text] == '+')) {
            ++text;  // (folded or open at first)
        }
        while (text < source.size() && source[text] == ' ') {
            ++text;
        }
        Block title;
        title.kind = BlockKind::Summary;
        title.callout = type;
        std::vector<Run> rest;
        bool first = true;
        for (Run& r: runs) {
            if (first && isBreak(r)) {
                first = false;
                continue;
            }
            if (r.source != NO_SOURCE && r.source < text) {
                if (r.source + r.sourceLength <= text || r.sourceLength != r.text.size()) {
                    continue;  // ("[!type]" itself)
                }
                r = part(r, text - r.source, r.text.size());
            }
            (first ? title.runs : rest).push_back(std::move(r));
        }
        if (title.runs.empty()) {
            std::string name = type;
            name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
            title.runs.push_back(Run{name});
        }
        title.textBegin = at;
        title.textEnd = std::min(text, source.size());
        for (const Run& r: title.runs) {
            if (r.source != NO_SOURCE) {
                title.textEnd = std::max(title.textEnd, r.source + r.sourceLength);
            }
        }
        quote.callout = type;
        if (rest.empty()) {
            quote.children.front() = std::move(title);
            return;
        }
        Block& body = quote.children.front();
        body.runs = std::move(rest);
        for (const Run& r: body.runs) {
            if (r.source != NO_SOURCE) {
                body.textBegin = r.source;
                break;
            }
        }
        quote.children.insert(quote.children.begin(), std::move(title));
    }

    /// An embedded document alone in its paragraph: a card with the link.
    void card(Block& b) const {
        if (b.runs.size() != 1 || !(b.runs.front().flags & Link) || b.runs.front().source == NO_SOURCE ||
            source.substr(b.runs.front().source, 3) != "![[") {
            return;
        }
        Block inner = b;
        b.runs.clear();
        b.kind = BlockKind::Quote;
        b.callout = "embed";
        b.children.push_back(std::move(inner));
    }

    Document& doc;
    std::string_view source;
    bool vault;
    bool comment = false;  ///< in a %%comment%%
};
}  // namespace

bool isPicture(std::string_view name) {
    return oneOf(extension(name), {"png", "jpg", "jpeg", "gif", "bmp", "svg", "webp", "avif", "heic", "heif"});
}

bool needsVault(std::string_view s) {
    if (s.find("%%") != std::string_view::npos) {
        return true;
    }
    for (size_t at = s.find('^'); at != std::string_view::npos; at = s.find('^', at + 1)) {
        if (at == 0 || isSpace(s[at - 1])) {
            return true;
        }
    }
    return false;
}

bool hasSingleLineBreak(std::string_view s) {
    bool before = false;
    while (!s.empty()) {
        const size_t end = s.find('\n');
        const bool words = !trimmed(s.substr(0, end)).empty();
        if (before && words) {
            return true;
        }
        before = words;
        s.remove_prefix(end == std::string_view::npos ? s.size() : end + 1);
    }
    return false;
}

void resolve(Document& doc, std::string_view source, bool vault) {
    const auto has = [&](std::string_view mark) { return source.find(mark) != std::string_view::npos; };
    if (has("![[") || has("==") || has("[!") || (has("![") && has("|")) || (vault && needsVault(source))) {
        Resolver(doc, source, vault).run();
    }
}

std::vector<std::string> notShown(const Document& doc) {
    std::vector<std::string> out;
    const auto add = [&](const std::string& s) {
        if (std::find(out.begin(), out.end(), s) == out.end()) {
            out.push_back(s);
        }
    };
    std::vector<const Block*> todo{&doc.root};
    while (!todo.empty()) {
        const Block* b = todo.back();
        todo.pop_back();
        if (const std::string language = lower(b->language);
            b->kind == BlockKind::CodeBlock && oneOf(language, {"dataview", "dataviewjs", "mermaid", "query", "base", "tasks", "button", "excalidraw"})) {
            add(language);
        }
        for (const Run& r: b->runs) {
            if ((r.flags & Link) && r.link >= 0 && static_cast<size_t>(r.link) < doc.links.size() && doc.wikiLinks[static_cast<size_t>(r.link)]) {
                const std::string& target = doc.links[static_cast<size_t>(r.link)];
                if (const std::string ext = extension(std::string_view(target).substr(0, target.find('#'))); isMedia(ext)) {
                    add(ext);
                }
            }
        }
        for (auto it = b->children.rbegin(); it != b->children.rend(); ++it) {
            todo.push_back(&*it);
        }
    }
    return out;
}

uint32_t calloutColor(std::string_view type) {
    static constexpr std::pair<std::string_view, uint32_t> COLORS[] = {
            {" abstract summary tldr tip hint important ", 0x00838f},
            {" success check done ", 0x2e7d32},
            {" question help faq warning caution attention ", 0xc25700},
            {" failure fail missing danger error bug ", 0xc62828},
            {" example ", 0x6a3fc4},
            {" quote cite embed ", 0x6b7280},
    };
    for (const auto& [types, color]: COLORS) {
        if (types.find(" " + std::string(type) + " ") != std::string_view::npos) {
            return color;
        }
    }
    return 0x1a5fd8;  // (note, info, todo and any other type)
}

std::optional<TypedLink> typedLink(std::string_view before) {
    constexpr size_t LONGEST = 80;
    const size_t line = before.rfind('\n') == std::string_view::npos ? 0 : before.rfind('\n') + 1;
    const std::string_view written = before.substr(line);
    const size_t open = written.rfind("[[");
    if (open == std::string_view::npos || written.size() - open - 2 > LONGEST ||
        written.find_first_of("[]|#", open + 2) != std::string_view::npos || (open > 0 && written[open - 1] == '\\') ||
        std::count(written.begin(), written.begin() + static_cast<std::ptrdiff_t>(open), '`') % 2 != 0) {
        return std::nullopt;
    }
    // (in a fenced block: after an odd number of fences)
    char fence = 0;
    for (size_t at = 0; at < line; at = before.find('\n', at) + 1) {
        const size_t text = before.find_first_not_of(' ', at);
        const std::string_view mark = text < line ? before.substr(text, 3) : std::string_view();
        if ((mark == "```" || mark == "~~~") && (fence == 0 || fence == mark[0])) {
            fence = fence == 0 ? mark[0] : '\0';
        }
    }
    if (fence != 0) {
        return std::nullopt;
    }
    return TypedLink{std::string(written.substr(open + 2)), open > 0 && written[open - 1] == '!',
                     written.substr(std::min(written.find_first_not_of(' '), written.size())).substr(0, 1) == "|"};
}

}  // namespace xqt::md::obsidian
