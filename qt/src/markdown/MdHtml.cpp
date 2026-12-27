#include "MdHtml.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <iterator>

namespace xqt::md::html {

namespace {

constexpr std::string_view BLANKS = " \t\r\n";

std::string_view trimmed(std::string_view s) {
    const size_t a = s.find_first_not_of(BLANKS);
    return a == std::string_view::npos ? std::string_view() : s.substr(a, s.find_last_not_of(BLANKS) - a + 1);
}

std::string lower(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

/// "&amp;" and the quotes in an attribute's value.
std::string decoded(std::string_view value) {
    static const std::pair<std::string_view, char> named[] = {{"&amp;", '&'}, {"&quot;", '"'}, {"&#39;", '\''}};
    std::string out;
    for (size_t i = 0; i < value.size();) {
        const auto* hit = std::find_if(std::begin(named), std::end(named),
                                       [&](const auto& n) { return value.substr(i, n.first.size()) == n.first; });
        if (hit != std::end(named)) {
            out += hit->second;
            i += hit->first.size();
        } else {
            out += value[i++];
        }
    }
    return out;
}

/// Where a tag that starts at `at` ("<") ends (after its ">"); npos if it is none (also a comment: not a tag).
size_t tagEnd(std::string_view s, size_t at) {
    size_t i = at + 1;
    if (i < s.size() && s[i] == '/') {
        ++i;
    }
    if (i >= s.size() || !std::isalpha(static_cast<unsigned char>(s[i]))) {
        return std::string_view::npos;
    }
    char quote = 0;
    for (; i < s.size(); ++i) {
        if (quote) {
            quote = s[i] == quote ? '\0' : quote;
        } else if (s[i] == '"' || s[i] == '\'') {
            quote = s[i];
        } else if (s[i] == '>') {
            return i + 1;
        }
    }
    return std::string_view::npos;
}

bool isBlockTag(const std::string& name) {
    return name == "figure" || name == "figcaption" || name == "details" || name == "summary";
}
bool isInlineTag(const std::string& name) {
    return name == "span" || name == "sub" || name == "sup" || name == "mark" || name == "u" || name == "br";
}

/// The formatting of the elements around a run.
struct Format {
    uint32_t flags = 0;
    int32_t color = -1;
    TextSize size;
};

/// What an element does to the text in it; nothing: it is not one of the set (its tags are text).
std::optional<Format> inside(const Tag& tag, Format f) {
    if (tag.name == "sub") {
        f.flags = (f.flags & ~static_cast<uint32_t>(Superscript)) | Subscript;
    } else if (tag.name == "sup") {
        f.flags = (f.flags & ~static_cast<uint32_t>(Subscript)) | Superscript;
    } else if (tag.name == "mark") {
        f.flags |= Highlight;
    } else if (tag.name == "u") {
        f.flags |= Underline;
    } else if (tag.name == "span") {
        const std::string* css = tag.attribute("style");
        const SpanStyle style = css ? parseStyle(*css) : SpanStyle{};
        if (!style.color && !style.size) {
            return std::nullopt;
        }
        f.flags |= Styled;
        if (style.color) {
            f.color = static_cast<int32_t>(*style.color);
        }
        if (style.size) {
            f.size = style.size->points > 0 ? *style.size : TextSize{f.size.points, f.size.scale * style.size->scale};
        }
    } else {
        return std::nullopt;
    }
    return f;
}

/// The tags in a text's runs. `pictures`: an <img> is a picture (in a <figure>).
void resolveRuns(std::vector<Run>& runs, Document& doc, bool pictures) {
    if (std::none_of(runs.begin(), runs.end(), [](const Run& r) { return r.flags & Html; })) {
        return;
    }
    struct Mark {
        std::optional<Tag> tag;
        bool paired = false;
    };
    std::vector<Mark> marks(runs.size());
    std::vector<size_t> open;  // the elements open at a run (their opening tags)
    for (size_t i = 0; i < runs.size(); ++i) {
        if (!(runs[i].flags & Html)) {
            continue;
        }
        marks[i].tag = parseTag(runs[i].text);
        if (!marks[i].tag || marks[i].tag->name == "br" || marks[i].tag->name == "img") {
            continue;
        }
        if (!marks[i].tag->closing) {
            open.push_back(i);
            continue;
        }
        // Its opening tag: the last one of that name (those after it are not closed: text)
        const auto it = std::find_if(open.rbegin(), open.rend(),
                                     [&](size_t k) { return marks[k].tag->name == marks[i].tag->name; });
        if (it != open.rend()) {
            marks[i].paired = marks[*it].paired = inside(*marks[*it].tag, {}).has_value();
            open.erase(std::prev(it.base()), open.end());
        }
    }
    std::vector<Run> out;
    out.reserve(runs.size());
    std::vector<Format> formats{Format{}};
    for (size_t i = 0; i < runs.size(); ++i) {
        Run r = std::move(runs[i]);
        const std::optional<Tag>& tag = marks[i].tag;
        if (marks[i].paired) {
            if (tag->closing) {
                formats.pop_back();
            } else {
                formats.push_back(*inside(*tag, formats.back()));
            }
            continue;
        }
        if (tag && tag->name == "br" && !tag->closing) {
            r.text = "\xe2\x80\xa8";  // a line break in the paragraph, as Markdown's own (its source: the tag)
            r.flags &= ~static_cast<uint32_t>(Html);
            if (i + 1 < runs.size() && runs[i + 1].source == NO_SOURCE && runs[i + 1].text == " ") {
                runs[i + 1].text.clear();  // (a line break of the source after it: no blank at the next line's start)
            }
        } else if (tag && tag->name == "img" && pictures) {
            if (const std::string* src = tag->attribute("src")) {
                const std::string* alt = tag->attribute("alt");
                r.text = alt ? *alt : std::string();
                r.flags = (r.flags & ~static_cast<uint32_t>(Html)) | Image;
                r.link = static_cast<int>(doc.links.size());
                doc.links.push_back(*src);
                doc.wikiLinks.push_back(false);
            }
        }
        const Format& f = formats.back();
        r.flags |= f.flags;
        r.color = f.color;
        r.size = f.size;
        if (!r.text.empty() || r.source != NO_SOURCE) {
            out.push_back(std::move(r));
        }
    }
    runs = std::move(out);
}

bool hasHtml(const Block& b) {
    return std::any_of(b.runs.begin(), b.runs.end(), [](const Run& r) { return r.flags & Html; }) ||
           std::any_of(b.children.begin(), b.children.end(), hasHtml);
}

/// An HTML block's text, and where its parts are in the source (a block in a quote has "> " between its lines).
struct BlockText {
    std::string text;
    struct Piece {
        size_t at;
        size_t source;
    };
    std::vector<Piece> pieces;

    explicit BlockText(const Block& b) {
        for (const Run& r: b.runs) {
            if (r.source != NO_SOURCE) {
                pieces.push_back({text.size(), r.source});
            }
            text += r.text;
        }
    }
    size_t toSource(size_t offset) const {
        const auto it = std::upper_bound(pieces.begin(), pieces.end(), offset,
                                         [](size_t o, const Piece& p) { return o < p.at; });
        return it == pieces.begin() ? NO_SOURCE : std::prev(it)->source + (offset - std::prev(it)->at);
    }
};

/// A block parsed from [from, …) of an HTML block's text as a part of the document.
void adopt(Block& b, size_t from, const BlockText& text, size_t firstLink) {
    for (Run& r: b.runs) {
        if (r.source != NO_SOURCE) {
            const size_t begin = r.source + from;
            r.source = text.toSource(begin);
            r.sourceLength = r.sourceLength == 0 ? 0 : text.toSource(begin + r.sourceLength - 1) + 1 - r.source;
        }
        if (r.link >= 0) {
            r.link += static_cast<int>(firstLink);
        }
    }
    for (size_t* at: {&b.taskMark, &b.textBegin}) {
        if (*at != NO_SOURCE) {
            *at = text.toSource(*at + from);
        }
    }
    if (b.textEnd != NO_SOURCE && b.textEnd > 0) {
        b.textEnd = text.toSource(b.textEnd + from - 1) + 1;
    }
    for (Block& c: b.children) {
        adopt(c, from, text, firstLink);
    }
}

/// An HTML block that is made of the set's tags alone (and Markdown between them, as Pandoc reads it): its blocks as
/// children. Anything else in it: left as it is, all of it is text.
void resolveBlock(Block& block, Document& doc, const std::function<Document(const std::string&)>& parseInner) {
    const BlockText text(block);
    const std::string_view s = text.text;
    if (trimmed(s).substr(0, 4) == "<!--") {
        return;  // (a comment)
    }
    std::vector<Block> children;
    size_t links = doc.links.size();
    size_t wikiLinks = doc.wikiLinks.size();
    BlockKind leaf = BlockKind::Paragraph;  // in a <figcaption> or a <summary>
    int figure = 0;                         // <figure> opened here (1), or before this block and closed here (-1)
    size_t from = 0;                        // the content since the last block tag
    const auto content = [&](size_t to) {
        const std::string part(s.substr(from, to - from));
        if (trimmed(part).empty()) {
            return;
        }
        Document inner = parseInner(part);
        const size_t firstLink = doc.links.size();
        for (Block& b: inner.root.children) {
            adopt(b, from, text, firstLink);
        }
        doc.links.insert(doc.links.end(), inner.links.begin(), inner.links.end());
        doc.wikiLinks.insert(doc.wikiLinks.end(), inner.wikiLinks.begin(), inner.wikiLinks.end());
        for (Block& b: inner.root.children) {
            // (an <img> outside the <figure> of this block: in one that was opened before, there is a blank line)
            const std::function<void(Block&)> read = [&](Block& c) {
                resolveRuns(c.runs, doc, figure > 0);
                std::for_each(c.children.begin(), c.children.end(), read);
            };
            read(b);
            b.inFigure = figure > 0;
            if (leaf != BlockKind::Paragraph && b.kind == BlockKind::Paragraph) {
                b.kind = leaf;
            }
            children.push_back(std::move(b));
        }
    };
    const auto refuse = [&] {
        doc.links.resize(links);
        doc.wikiLinks.resize(wikiLinks);
    };
    for (size_t at = s.find('<'); at != std::string_view::npos; at = s.find('<', at + 1)) {
        const size_t end = tagEnd(s, at);
        const auto tag = end == std::string_view::npos ? std::nullopt : parseTag(s.substr(at, end - at));
        if (!tag) {
            continue;  // (a "<" in the text)
        }
        if (!isBlockTag(tag->name)) {
            if (!isInlineTag(tag->name) && !(tag->name == "img" && figure > 0)) {
                return refuse();
            }
            at = end - 1;
            continue;
        }
        content(at);
        if (tag->name == "figure") {
            figure = tag->closing ? (figure > 0 ? 0 : -1) : 1;
        } else if (tag->name == "figcaption") {
            leaf = tag->closing ? BlockKind::Paragraph : BlockKind::Caption;
        } else if (tag->name == "summary") {
            leaf = tag->closing ? BlockKind::Paragraph : BlockKind::Summary;
        }
        from = end;
        at = end - 1;
    }
    content(s.size());
    if (std::any_of(children.begin(), children.end(), hasHtml)) {
        return refuse();
    }
    block.known = true;
    block.figure = figure;
    block.runs.clear();
    block.children = std::move(children);
}

void walk(Block& b, Document& doc, const std::function<Document(const std::string&)>& parseInner) {
    if (b.kind == BlockKind::Html) {
        resolveBlock(b, doc, parseInner);
        return;
    }
    resolveRuns(b.runs, doc, false);
    for (Block& c: b.children) {
        walk(c, doc, parseInner);
    }
}

std::optional<uint32_t> colorOf(std::string_view value) {
    const std::string v = lower(trimmed(value));
    if (!v.empty() && v[0] == '#') {
        const std::string digits = v.substr(1);
        if ((digits.size() != 3 && digits.size() != 6) ||
            digits.find_first_not_of("0123456789abcdef") != std::string::npos) {
            return std::nullopt;
        }
        std::string full = digits;
        if (digits.size() == 3) {
            full = {digits[0], digits[0], digits[1], digits[1], digits[2], digits[2]};
        }
        return static_cast<uint32_t>(std::strtoul(full.c_str(), nullptr, 16));
    }
    if (v.substr(0, 4) == "rgb(" && v.back() == ')') {
        uint32_t rgb = 0;
        const char* p = v.c_str() + 4;
        for (int i = 0; i < 3; ++i) {
            char* end = nullptr;
            const long n = std::strtol(p, &end, 10);
            const size_t next = std::string_view(end).find_first_not_of(' ');
            if (end == p || n < 0 || n > 255 || next == std::string_view::npos || end[next] != (i < 2 ? ',' : ')')) {
                return std::nullopt;
            }
            rgb = rgb << 8 | static_cast<uint32_t>(n);
            p = end + next + 1;
        }
        return rgb;
    }
    static const std::pair<std::string_view, uint32_t> named[] = {
            {"black", 0x000000},  {"white", 0xffffff},  {"red", 0xff0000},     {"green", 0x008000},
            {"blue", 0x0000ff},   {"yellow", 0xffff00}, {"orange", 0xffa500},  {"purple", 0x800080},
            {"gray", 0x808080},   {"grey", 0x808080},   {"silver", 0xc0c0c0},  {"maroon", 0x800000},
            {"olive", 0x808000},  {"lime", 0x00ff00},   {"teal", 0x008080},    {"navy", 0x000080},
            {"aqua", 0x00ffff},   {"cyan", 0x00ffff},   {"fuchsia", 0xff00ff}, {"magenta", 0xff00ff},
            {"brown", 0xa52a2a},  {"pink", 0xffc0cb},   {"crimson", 0xdc143c}, {"darkred", 0x8b0000},
            {"darkgreen", 0x006400}, {"darkblue", 0x00008b}, {"lightgray", 0xd3d3d3}, {"darkgray", 0xa9a9a9},
    };
    for (const auto& [name, rgb]: named) {
        if (v == name) {
            return rgb;
        }
    }
    return std::nullopt;
}

std::optional<TextSize> sizeOf(std::string_view value) {
    const std::string v = lower(trimmed(value));
    char* end = nullptr;
    const double n = std::strtod(v.c_str(), &end);
    if (end == v.c_str() || !(n > 0)) {
        return std::nullopt;
    }
    // (a text has a size one can read and draw: 1 to 400 points, a tenth to twenty times the text around it)
    const std::string unit(trimmed(end));
    if (unit == "pt") {
        return TextSize{std::clamp(n, 1.0, 400.0), 1};
    }
    if (unit == "px") {
        return TextSize{std::clamp(n * 0.75, 1.0, 400.0), 1};
    }
    if (unit == "em" || unit == "rem") {
        return TextSize{0, std::clamp(n, 0.1, 20.0)};
    }
    if (unit == "%") {
        return TextSize{0, std::clamp(n / 100, 0.1, 20.0)};
    }
    return std::nullopt;
}

}  // namespace

const std::string* Tag::attribute(std::string_view wanted) const {
    for (const auto& [name, value]: attributes) {
        if (name == wanted) {
            return &value;
        }
    }
    return nullptr;
}

std::optional<Tag> parseTag(std::string_view s) {
    if (s.size() < 3 || s[0] != '<' || tagEnd(s, 0) != s.size()) {
        return std::nullopt;
    }
    Tag tag;
    size_t i = 1;
    if (s[i] == '/') {
        tag.closing = true;
        ++i;
    }
    const size_t name = i;
    while (i < s.size() && (std::isalnum(static_cast<unsigned char>(s[i])) || s[i] == '-')) {
        ++i;
    }
    tag.name = lower(s.substr(name, i - name));
    const size_t last = s.size() - 1;  // (the ">")
    while (i < last) {
        i = s.find_first_not_of(" \t\r\n/", i);
        if (i >= last) {
            break;
        }
        const size_t from = i;
        while (i < last && s[i] != '=' && s[i] != '/' && BLANKS.find(s[i]) == std::string_view::npos) {
            ++i;
        }
        const std::string attribute = lower(s.substr(from, i - from));
        size_t eq = s.find_first_not_of(BLANKS, i);
        std::string value;
        if (eq < last && s[eq] == '=') {
            i = std::min(s.find_first_not_of(BLANKS, eq + 1), last);
            if (s[i] == '"' || s[i] == '\'') {
                const size_t close = std::min(s.find(s[i], i + 1), last);
                value = decoded(s.substr(i + 1, close - i - 1));
                i = std::min(close + 1, last);
            } else {
                const size_t start = i;
                while (i < last && BLANKS.find(s[i]) == std::string_view::npos) {
                    ++i;
                }
                value = decoded(s.substr(start, i - start));
            }
        } else if (i == from) {
            ++i;  // (a stray "=")
        }
        if (!attribute.empty()) {
            tag.attributes.emplace_back(attribute, std::move(value));
        }
    }
    return tag;
}

SpanStyle parseStyle(std::string_view css) {
    SpanStyle out;
    for (size_t at = 0; at < css.size();) {
        const size_t end = std::min(css.find(';', at), css.size());
        const std::string_view part = css.substr(at, end - at);
        at = end + 1;
        const size_t colon = part.find(':');
        if (colon == std::string_view::npos) {
            continue;
        }
        const std::string name = lower(trimmed(part.substr(0, colon)));
        if (name == "color") {
            out.color = colorOf(part.substr(colon + 1));
        } else if (name == "font-size") {
            out.size = sizeOf(part.substr(colon + 1));
        }
    }
    return out;
}

void resolve(Document& doc, const std::function<Document(const std::string&)>& parseInner) {
    for (Block& b: doc.root.children) {
        walk(b, doc, parseInner);
    }
}

}  // namespace xqt::md::html
