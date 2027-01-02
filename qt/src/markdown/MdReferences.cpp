#include "MdReferences.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdlib>
#include <functional>
#include <iterator>
#include <mutex>
#include <set>
#include <utility>

#include "MdObsidian.h"
#include "MdText.h"

namespace xqt::md::refs {

namespace {
using namespace text;

constexpr std::string_view CONT = "<!-- xqt:cont";
constexpr std::string_view NBSP = "\xc2\xa0";

bool alnum(char c) { return std::isalnum(static_cast<unsigned char>(c)) || static_cast<unsigned char>(c) >= 0x80; }

/// The end of a label's name at `at` (Pandoc's citation keys: letters, digits and "_", single marks between them).
size_t nameEnd(std::string_view s, size_t at) {
    static constexpr std::string_view INNER = ":.#$%&-+?<>~/";
    size_t i = at;
    while (i < s.size()) {
        if (alnum(s[i]) || s[i] == '_') {
            ++i;
        } else if (i > at && INNER.find(s[i]) != std::string_view::npos && i + 1 < s.size() &&
                   (alnum(s[i + 1]) || s[i + 1] == '_')) {
            i += 2;
        } else {
            break;
        }
    }
    return i;
}

/// "fig", "eq", "tbl" or "sec": what a label or a reference is about ("": none of them).
std::string_view kindOf(std::string_view id) {
    for (const std::string_view kind: {"fig", "eq", "tbl", "sec"}) {
        if (id.size() > kind.size() + 1 && id.substr(0, kind.size()) == kind && id[kind.size()] == ':') {
            return kind;
        }
    }
    return {};
}

// --- the attributes "{#id .class key=value}" -------------------------------------------------------------------------

struct Attributes {
    std::string id;
    bool unnumbered = false;
};

/// What is between the braces; nothing if it is not a list of attributes.
std::optional<Attributes> attributesOf(std::string_view s) {
    Attributes out;
    bool any = false;
    for (size_t i = 0; i < s.size();) {
        if (s[i] == ' ') {
            ++i;
            continue;
        }
        size_t end = i;
        char quote = 0;
        while (end < s.size() && (quote || s[end] != ' ')) {
            if (s[end] == '"') {
                quote = quote ? '\0' : '"';
            }
            ++end;
        }
        const std::string_view item = s.substr(i, end - i);
        if (item == "-") {
            out.unnumbered = true;
        } else if (item[0] == '#' && item.size() > 1 && nameEnd(item, 1) == item.size()) {
            out.id = std::string(item.substr(1));
        } else if (item[0] == '.' && item.size() > 1) {
            out.unnumbered = out.unnumbered || item == ".unnumbered";
        } else if (!(item.find('=') != std::string_view::npos && alnum(item[0]))) {
            return std::nullopt;
        }
        any = true;
        i = end;
    }
    return any ? std::optional(out) : std::nullopt;
}

bool exact(const Run& r) { return r.source != NO_SOURCE && r.sourceLength == r.text.size(); }
/// Text that is read for marks: as it is in the source, not code, a formula, HTML or a picture.
bool readable(const Run& r) { return exact(r) && !(r.flags & (Code | Math | Html | Image | Marker)); }

/// md4c gives a text in parts: those that belong together as one run.
void joinRuns(std::vector<Run>& runs) {
    std::vector<Run> out;
    out.reserve(runs.size());
    for (Run& r: runs) {
        if (!out.empty() && readable(r) && readable(out.back()) && out.back().flags == r.flags &&
            out.back().link == r.link && out.back().color == r.color && out.back().size == r.size &&
            out.back().source + out.back().sourceLength == r.source) {
            out.back().text += r.text;
            out.back().sourceLength += r.sourceLength;
        } else {
            out.push_back(std::move(r));
        }
    }
    runs = std::move(out);
}

/// Take the first / last n bytes of an exact run's text away (they stay in the source: marks).
void cutFront(Run& r, size_t n) {
    r.text.erase(0, n);
    r.source += n;
    r.sourceLength -= n;
}
void cutBack(Run& r, size_t n) {
    r.text.resize(r.text.size() - n);
    r.sourceLength -= n;
}

/// The attributes at the end of a text, with the spaces before them; they are taken out of the run.
std::optional<Attributes> takeAttributes(std::vector<Run>& runs) {
    if (runs.empty() || !readable(runs.back())) {
        return std::nullopt;
    }
    Run& last = runs.back();
    const size_t end = last.text.find_last_not_of(" \t");
    const size_t open = last.text.rfind('{');
    if (end == std::string::npos || last.text[end] != '}' || open == std::string::npos) {
        return std::nullopt;
    }
    auto a = attributesOf(std::string_view(last.text).substr(open + 1, end - open - 1));
    if (a) {
        const size_t text = last.text.find_last_not_of(" \t", open == 0 ? 0 : open - 1);
        cutBack(last, last.text.size() - (open == 0 || text == std::string::npos ? 0 : text + 1));
        if (last.text.empty()) {
            runs.pop_back();
        }
    }
    return a;
}

/// A run that stands for a piece of the source it does not show: a place in it is the whole of it, which the engine
/// tells by the two lengths (an entity). If they happen to be the same, a character of no width makes them differ.
Run standIn(const Run& around, std::string shown, size_t source, size_t length, uint32_t flags, int link) {
    Run r = around;
    r.text = std::move(shown);
    r.source = source;
    r.sourceLength = length;
    r.flags |= flags;
    r.link = link >= 0 ? link : r.link;
    if (r.text.size() == length) {
        r.text += "\xe2\x81\xa0";  // (U+2060, word joiner)
    }
    return r;
}

std::string plain(const std::vector<Run>& runs) {
    std::string out;
    for (const Run& r: runs) {
        out += r.text;
    }
    return out;
}

// --- the numbers in a slice's first line -----------------------------------------------------------------------------

std::string encoded(const std::string& s) {
    static const char* HEX = "0123456789ABCDEF";
    std::string out;
    for (const char c: s) {
        if (std::isalnum(static_cast<unsigned char>(c)) || c == ':' || c == '_' || c == '.' || c == '^' ||
            (c == '-' && (out.empty() || out.back() != '-'))) {
            out += c;
        } else {
            out += '%';
            out += HEX[static_cast<unsigned char>(c) >> 4];
            out += HEX[static_cast<unsigned char>(c) & 15];
        }
    }
    return out;
}
std::string decoded(std::string_view s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size()) {
            out += static_cast<char>(std::strtol(std::string(s.substr(i + 1, 2)).c_str(), nullptr, 16));
            i += 2;
        } else {
            out += s[i];
        }
    }
    return out;
}

/// " num=1.2.0.0.0.0;3;4;1;s ref=fig:gear~3,^1~2"
/// In the first line of a slice: the text is in a vault
constexpr std::string_view VAULT = " vault";
/// Its single line breaks are line breaks
constexpr std::string_view LINES = " lines";

std::string written(const Numbers& n) {
    std::string out;
    if (n.sections || !(n.counters == Counters{})) {
        out = " num=";
        for (size_t i = 0; i < n.counters.section.size(); ++i) {
            out += (i > 0 ? "." : "") + std::to_string(n.counters.section[i]);
        }
        out += ";" + std::to_string(n.counters.figure) + ";" + std::to_string(n.counters.equation) + ";" +
               std::to_string(n.counters.table) + (n.sections ? ";s" : "");
    }
    for (auto it = n.known.begin(); it != n.known.end(); ++it) {
        out += (it == n.known.begin() ? " ref=" : ",") + encoded(it->first) + "~" + encoded(it->second);
    }
    out += n.vault ? VAULT : std::string_view();
    out += n.lineBreaks ? LINES : std::string_view();
    return out;
}

std::string_view field(std::string_view line, std::string_view name) {
    const size_t at = line.find(name);
    if (at == std::string_view::npos) {
        return {};
    }
    const std::string_view rest = line.substr(at + name.size());
    return rest.substr(0, rest.find(' '));
}

bool isSliceLine(std::string_view line) {
    return line.substr(0, CONT.size()) == CONT || line.substr(0, FIRST.size()) == FIRST;
}

Numbers readNumbers(std::string_view line) {
    Numbers n;
    if (!isSliceLine(line)) {
        return n;
    }
    n.vault = line.find(VAULT) != std::string_view::npos;
    n.lineBreaks = line.find(LINES) != std::string_view::npos;
    const std::string num(field(line, " num="));
    if (!num.empty()) {
        const char* p = num.c_str();
        std::vector<int> values;
        while (*p) {
            char* end = nullptr;
            const long v = std::strtol(p, &end, 10);
            if (end == p) {
                n.sections = *p == 's';
                break;
            }
            values.push_back(static_cast<int>(v));
            p = *end ? end + 1 : end;
        }
        values.resize(9);
        std::copy_n(values.begin(), 6, n.counters.section.begin());
        n.counters.figure = values[6];
        n.counters.equation = values[7];
        n.counters.table = values[8];
    }
    std::string_view ref = field(line, " ref=");
    while (!ref.empty()) {
        const std::string_view one = ref.substr(0, ref.find(','));
        ref.remove_prefix(std::min(ref.size(), one.size() + 1));
        if (const size_t sep = one.find('~'); sep != std::string_view::npos) {
            n.known[decoded(one.substr(0, sep))] = decoded(one.substr(sep + 1));
        }
    }
    return n;
}

// --- reading a text --------------------------------------------------------------------------------------------------

/// "[^id]" at `at`: its id's end (at the "]"); npos if it is none.
size_t noteEnd(std::string_view s, size_t at) {
    if (s.substr(at, 2) != "[^") {
        return std::string_view::npos;
    }
    const size_t end = s.find_first_of(" \t[]^", at + 2);
    return end == std::string_view::npos || s[end] != ']' || end == at + 2 ? std::string_view::npos : end;
}

/// The first letter as a capital (a to z, and those of Latin-1 as "é").
std::string capitalized(std::string w) {
    if (!w.empty() && w[0] >= 'a' && w[0] <= 'z') {
        w[0] = static_cast<char>(w[0] - 'a' + 'A');
    } else if (w.size() > 1 && w[0] == '\xc3') {
        const auto c = static_cast<unsigned char>(w[1]);
        if (c >= 0xa0 && c <= 0xbe && c != 0xb7) {
            w[1] = static_cast<char>(c - 0x20);
        }
    }
    return w;
}
const Names::Word& wordOf(const Names& names, std::string_view kind) {
    return kind == "fig" ? names.figure : kind == "eq" ? names.equation : kind == "tbl" ? names.table : names.section;
}

struct Current {
    std::mutex mutex;
    std::shared_ptr<const Names> names = std::make_shared<const Names>();
    std::atomic<uint64_t> generation{0};
};
Current& current() {
    static Current c;
    return c;
}

class Resolver {
public:
    Resolver(Document& doc, std::string_view source, const Numbers& start):
            doc(doc), source(source), n(start), counters(start.counters) {}

    void run() {
        siblings(doc.root.children);
        for (const auto& [id, number]: numberOfNotes()) {
            notes.emplace(id, number);
        }
        uses(doc.root);
        doc.numberSections = n.sections;
    }

private:
    // First the labels: what is numbered, in the order of the text
    void siblings(std::vector<Block>& blocks) {
        for (size_t i = 0; i < blocks.size(); ++i) {
            Block& b = blocks[i];
            const bool wasTight = tight;
            switch (b.kind) {
                case BlockKind::Heading:
                    heading(b);
                    break;
                case BlockKind::Paragraph:
                    paragraph(b, i > 0 ? &blocks[i - 1] : nullptr, i + 1 < blocks.size() ? &blocks[i + 1] : nullptr);
                    break;
                case BlockKind::Html:
                    siblings(b.children);
                    htmlFigure = b.figure > 0 || (b.figure == 0 && htmlFigure);
                    break;
                default:
                    if (b.kind != BlockKind::ListItem) {  // (an item: as its list)
                        tight = b.tight && (b.kind == BlockKind::BulletList || b.kind == BlockKind::OrderedList);
                    }
                    siblings(b.children);
                    tight = wasTight;
            }
        }
    }

    void counted(size_t offset) { doc.steps.push_back({offset == NO_SOURCE ? 0 : offset, counters}); }

    void label(std::string id, std::string number, std::string text, size_t offset, bool automatic = false) {
        doc.labels.push_back({std::move(id), std::move(number), std::move(text), offset, automatic});
    }

    void heading(Block& b) {
        joinRuns(b.runs);
        const Attributes a = takeAttributes(b.runs).value_or(Attributes{});
        std::string number;
        if (!a.unnumbered) {
            const auto level = static_cast<size_t>(std::clamp(b.level, 1, 6));
            ++counters.section[level - 1];
            std::fill(counters.section.begin() + static_cast<std::ptrdiff_t>(level), counters.section.end(), 0);
            for (size_t i = 0; i < level; ++i) {
                number += (i > 0 ? "." : "") + std::to_string(counters.section[i]);
            }
            counted(b.textBegin);
        }
        if (n.sections) {
            b.number = number;
        }
        std::string text = plain(b.runs);
        for (size_t at = text.find("[^"); at != std::string::npos; at = text.find("[^", at)) {  // (its footnotes)
            const size_t end = noteEnd(text, at);
            end == std::string::npos ? ++at : (text.erase(at, end + 1 - at), at);
        }
        label(a.id.empty() ? automaticId(text) : a.id, number, text, b.textBegin, a.id.empty());
    }

    void paragraph(Block& b, const Block* before, const Block* after) {
        if (b.runs.empty()) {
            return;
        }
        joinRuns(b.runs);
        if (note(b)) {
            return;
        }
        const Run& first = b.runs.front();
        // ": Caption" or "Table: Caption" beside a table (with a label anywhere: the page may break between them)
        if (readable(first) && first.flags == 0) {
            const size_t mark = first.text.substr(0, 2) == ": " ? 2 : first.text.substr(0, 7) == "Table: " ? 7 : 0;
            const bool beside = (before && (before->kind == BlockKind::Table || captionGoesOn(*before))) ||
                                (after && after->kind == BlockKind::Table);
            const Run& last = b.runs.back();
            if (mark > 0 && (beside || (readable(last) && last.text.find("{#tbl:") != std::string::npos))) {
                cutFront(b.runs.front(), mark);
                b.kind = BlockKind::Caption;
                const auto a = takeAttributes(b.runs);
                if (a && kindOf(a->id) == "tbl") {
                    const std::string number = std::to_string(++counters.table);
                    counted(b.textBegin);
                    b.number = called->tableTitle + std::string(NBSP) + number;
                    label(a->id, number, plain(b.runs), b.textBegin);
                }
                return;
            }
        }
        figure(b);
        equations(b);
    }

    /// The first line of a page that begins with the caption of the table before it.
    static bool captionGoesOn(const Block& b) {
        return b.kind == BlockKind::Html && !b.runs.empty() && b.runs[0].text.find("<!-- xqt:cont caption") == 0;
    }

    /// A picture alone in its paragraph is a figure, its alt text the caption (Pandoc's implicit_figures); with a label
    /// it has a number. As in Pandoc not: without an alt text, with a "\\" after it, in a tight list, in a link; nor in a
    /// <figure>, which has its <figcaption>.
    void figure(Block& b) {
        if (b.runs.empty() || b.runs.size() > 2 || !(b.runs[0].flags & Image)) {
            return;
        }
        Attributes a;
        bool captioned = true;
        if (b.runs.size() == 2) {
            std::vector<Run> rest{b.runs[1]};
            if (!readable(rest[0])) {
                return;
            }
            if (rest[0].text == "\\") {
                captioned = false;
            } else if (const auto read = rest[0].text[0] == '{' ? takeAttributes(rest) : std::nullopt;
                       read && rest.empty()) {
                a = *read;
            } else {
                return;
            }
            b.runs.pop_back();
        }
        const Run& picture = b.runs[0];
        const bool labelled = kindOf(a.id) == "fig";
        const size_t after = picture.source == NO_SOURCE ? source.size() : picture.source + picture.sourceLength;
        const bool linked = after < source.size() && source[after] == ']';
        Block caption;
        caption.kind = BlockKind::Caption;
        caption.inFigure = true;
        if (const auto alt = doc.alts.find(picture.link); alt != doc.alts.end()) {
            caption.runs = alt->second;
            joinRuns(caption.runs);
        }
        const std::string text = plain(caption.runs);
        if (labelled) {
            const std::string number = std::to_string(++counters.figure);
            counted(picture.source);
            caption.number = called->figureTitle + std::string(NBSP) + number;
            label(a.id, number, text, picture.source);
        } else {
            if (!a.id.empty()) {
                label(a.id, "", text, picture.source);  // (a link may lead to it)
            }
            if (!captioned || blank(text) || tight || linked || htmlFigure || b.inFigure) {
                return;
            }
        }
        b.inFigure = true;
        b.children.push_back(std::move(caption));
    }

    /// $$…$$ {#eq:x}: the label right after the formula.
    void equations(Block& b) {
        for (size_t i = 1; i < b.runs.size(); ++i) {
            Run& r = b.runs[i];
            if (!(b.runs[i - 1].flags & DisplayMath) || !readable(r)) {
                continue;
            }
            const size_t open = r.text.find_first_not_of(' ');
            const size_t close = r.text.find('}');
            if (open == std::string::npos || r.text[open] != '{' || close == std::string::npos) {
                continue;
            }
            const auto a = attributesOf(std::string_view(r.text).substr(open + 1, close - open - 1));
            if (!a || kindOf(a->id) != "eq") {
                continue;
            }
            cutFront(r, close + 1);
            const std::string number = std::to_string(++counters.equation);
            b.runs[i - 1].number = "(" + number + ")";
            size_t first = i - 1;  // (a formula of several lines: several runs)
            std::string tex;
            while (first > 0 && (b.runs[first - 1].flags & DisplayMath)) {
                --first;
            }
            for (size_t k = first; k < i; ++k) {
                tex += b.runs[k].text;
            }
            const size_t at = b.runs[first].source != NO_SOURCE ? b.runs[first].source : b.textBegin;
            counted(at);
            label(a->id, number, tex, at);
            if (r.text.empty()) {
                b.runs.erase(b.runs.begin() + static_cast<std::ptrdiff_t>(i));
                --i;
            }
        }
    }

    /// "[^1]: text", also several of them on lines right after each other: a block of notes.
    bool note(Block& b) {
        const auto starts = [&](size_t i) {
            const Run& r = b.runs[i];
            const size_t end = readable(r) && (i == 0 || b.runs[i - 1].source == NO_SOURCE) ? noteEnd(r.text, 0)
                                                                                            : std::string::npos;
            return end != std::string::npos && r.text.substr(end + 1, 1) == ":" ? end : std::string::npos;
        };
        if (starts(0) == std::string::npos) {
            return false;
        }
        std::vector<Block> found;
        for (size_t i = 0; i < b.runs.size(); ++i) {
            Run& r = b.runs[i];
            if (const size_t end = starts(i); end != std::string::npos) {
                if (!found.empty() && !found.back().runs.empty() && found.back().runs.back().source == NO_SOURCE) {
                    found.back().runs.pop_back();  // (the line break before it)
                }
                Block one;
                one.kind = BlockKind::Footnote;
                one.label = r.text.substr(2, end - 2);
                const size_t mark = r.text.find_first_not_of(" \t", end + 2);
                Run number = r;  // (the mark: its number is put there when the uses are counted)
                const size_t length = mark == std::string::npos ? r.text.size() : mark;
                number.text = r.text.substr(0, length);
                number.sourceLength = length;
                one.runs.push_back(std::move(number));
                one.textBegin = r.source;
                cutFront(r, length);
                defined.insert(one.label);
                found.push_back(std::move(one));
            }
            if (!r.text.empty() || r.source == NO_SOURCE) {
                found.back().runs.push_back(std::move(r));
            }
        }
        for (Block& one: found) {
            const Run& last = one.runs.back();
            one.textEnd = last.source == NO_SOURCE ? one.textBegin : last.source + last.sourceLength;
        }
        b.kind = BlockKind::Footnotes;
        b.runs.clear();
        b.children = std::move(found);
        return true;
    }

    // Then the footnotes, numbered in the order they are used
    std::map<std::string, std::string> numberOfNotes() {
        std::map<std::string, std::string> out;
        std::function<void(const Block&)> walk = [&](const Block& b) {
            for (const Run& r: b.runs) {
                if (!readable(r) || (r.flags & Link)) {
                    continue;
                }
                for (size_t at = r.text.find("[^"); at != std::string::npos; at = r.text.find("[^", at + 1)) {
                    const size_t end = noteEnd(r.text, at);
                    if (end == std::string::npos || (b.kind == BlockKind::Footnote && &r == &b.runs.front())) {
                        continue;
                    }
                    const std::string id = r.text.substr(at + 2, end - at - 2);
                    if (const auto known = n.known.find("^" + id); known != n.known.end()) {
                        out.emplace(id, known->second);
                    } else if (defined.count(id) && !out.count(id)) {
                        out.emplace(id, std::to_string(out.size() + 1));
                    }
                }
            }
            for (const Block& c: b.children) {
                walk(c);
            }
        };
        walk(doc.root);
        for (const std::string& id: defined) {  // (used on another page)
            if (const auto known = n.known.find("^" + id); known != n.known.end()) {
                out.emplace(id, known->second);
            }
        }
        return out;
    }

    int link(const std::string& target) {
        doc.links.push_back(target);
        doc.wikiLinks.push_back(false);
        return static_cast<int>(doc.links.size()) - 1;
    }

    std::optional<std::string> numberOf(const std::string& id) const {
        if (const auto known = n.known.find(id); known != n.known.end()) {
            return known->second;
        }
        for (const Label& l: doc.labels) {
            if (l.id == id && !l.automatic) {
                return l.number;
            }
        }
        return std::nullopt;
    }

    // At last what refers to them
    void uses(Block& b) {
        if (b.kind == BlockKind::Footnote) {
            Run& mark = b.runs.front();
            const auto number = notes.find(b.label);
            if (number != notes.end()) {
                doc.uses.push_back({"^" + b.label, mark.source});
                label("fn:" + b.label, number->second, plain({b.runs.begin() + 1, b.runs.end()}), mark.source, true);
                b.number = number->second;
                mark = standIn(mark, number->second + std::string(NBSP), mark.source, mark.sourceLength,
                               Link | Reference | Superscript, link("#fnref:" + b.label));
            } else {
                doc.uses.push_back({"^" + b.label, mark.source});
            }
        }
        for (size_t i = 0; i < b.runs.size(); ++i) {
            if (!readable(b.runs[i]) || (b.runs[i].flags & Link) || b.runs[i].text.find_first_of("@[") == std::string::npos ||
                (i == 0 && b.kind == BlockKind::Footnote)) {
                continue;
            }
            std::vector<Run> parts = split(b.runs[i], i > 0 && !b.runs[i - 1].text.empty() ? b.runs[i - 1].text.back() : ' ');
            if (parts.size() == 1 && parts[0].text == b.runs[i].text) {
                continue;
            }
            const auto at = b.runs.begin() + static_cast<std::ptrdiff_t>(i);
            const size_t count = parts.size();
            b.runs.erase(at);
            b.runs.insert(b.runs.begin() + static_cast<std::ptrdiff_t>(i), std::make_move_iterator(parts.begin()),
                          std::make_move_iterator(parts.end()));
            i += count - 1;
        }
        for (Block& c: b.children) {
            uses(c);
        }
    }

    /// One reference in a text: "@fig:gear" from `at` on.
    struct Use {
        std::string id;        ///< "fig:gear"
        bool capital = false;  ///< "@Fig:gear": "Fig. 3"
        size_t end = 0;
    };
    static std::optional<Use> useAt(std::string_view s, size_t at) {
        if (at >= s.size() || s[at] != '@') {
            return std::nullopt;
        }
        Use u;
        u.end = nameEnd(s, at + 1);
        u.id = std::string(s.substr(at + 1, u.end - at - 1));
        if (!u.id.empty() && std::isupper(static_cast<unsigned char>(u.id[0]))) {
            u.capital = true;
            u.id[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(u.id[0])));
        }
        return kindOf(u.id).empty() ? std::nullopt : std::optional(u);
    }
    /// "[@fig:a; -@fig:b]" from `at` on: its references and where each begins and ends; empty if it is none.
    struct Item {
        Use use;
        bool bare = false;  ///< "-@fig:a": the number alone
        size_t begin = 0;
        size_t end = 0;
    };
    static std::vector<Item> listAt(std::string_view s, size_t at) {
        std::vector<Item> out;
        size_t i = at + 1;
        size_t begin = at;
        for (;;) {
            while (i < s.size() && s[i] == ' ') {
                ++i;
            }
            const bool bare = i < s.size() && s[i] == '-';
            const auto use = useAt(s, bare ? i + 1 : i);
            if (!use) {
                return {};
            }
            i = use->end;
            while (i < s.size() && s[i] == ' ') {
                ++i;
            }
            if (i >= s.size() || (s[i] != ';' && s[i] != ']')) {
                return {};
            }
            out.push_back({*use, bare, begin, i + (s[i] == ']' ? 1 : 0)});
            if (s[i] == ']') {
                return out;
            }
            begin = i++;
        }
    }

    std::string word(std::string_view kind, bool capital, bool several) const {
        const Names::Word& w = wordOf(*called, kind);
        const std::string& shown = several ? w.several : w.one;
        return (capital ? capitalized(shown) : shown) + std::string(NBSP);
    }

    /// A run with its references and footnote marks as runs of their own.
    std::vector<Run> split(const Run& r, char previous) {
        std::vector<Run> out;
        const std::string_view s = r.text;
        size_t from = 0;  // the text since the last reference
        const auto flush = [&](size_t to) {
            if (to > from) {
                Run t = r;
                t.text = std::string(s.substr(from, to - from));
                t.source = r.source + from;
                t.sourceLength = to - from;
                out.push_back(std::move(t));
            }
        };
        const auto refer = [&](const std::vector<Item>& items) {
            for (size_t k = 0; k < items.size(); ++k) {
                const Item& it = items[k];
                doc.uses.push_back({it.use.id, r.source + it.begin});
                const auto number = numberOf(it.use.id);
                if (!number) {  // (no such label: as typed, marked)
                    Run bad = r;
                    bad.text = std::string(s.substr(it.begin, it.end - it.begin));
                    bad.source = r.source + it.begin;
                    bad.sourceLength = it.end - it.begin;
                    bad.flags |= BadReference;
                    out.push_back(std::move(bad));
                    continue;
                }
                const std::string_view kind = kindOf(it.use.id);
                const bool goesOn = k > 0 && kindOf(items[k - 1].use.id) == kind;
                const bool several = k + 1 < items.size() && kindOf(items[k + 1].use.id) == kind;
                std::string shown = k > 0 ? ", " : "";
                if (!it.bare && !goesOn) {
                    shown += word(kind, it.use.capital, several);
                }
                out.push_back(standIn(r, shown + *number, r.source + it.begin, it.end - it.begin, Link | Reference,
                                      link("#" + it.use.id)));
            }
            from = items.back().end;
        };
        // (a "\\@" or "\\[" is the character: md4c begins a text after the "\\")
        const bool escaped = r.source > 0 && r.source <= source.size() && source[r.source - 1] == '\\' && previous != '\\';
        for (size_t i = escaped ? 1 : 0; i < s.size(); ++i) {
            const char before = i > 0 ? s[i - 1] : previous;
            if (s[i] == '@' && !alnum(before)) {
                if (const auto use = useAt(s, i)) {
                    flush(i);
                    refer({Item{*use, false, i, use->end}});
                    i = from - 1;
                }
            } else if (s[i] == '[') {
                if (const auto items = listAt(s, i); !items.empty()) {
                    flush(i);
                    refer(items);
                    i = from - 1;
                } else if (const size_t end = noteEnd(s, i); end != std::string_view::npos) {
                    const std::string id(s.substr(i + 2, end - i - 2));
                    doc.uses.push_back({"^" + id, r.source + i});
                    if (const auto number = notes.find(id); number != notes.end()) {
                        flush(i);
                        if (used.insert(id).second) {
                            label("fnref:" + id, number->second, "", r.source + i, true);
                        }
                        out.push_back(standIn(r, number->second, r.source + i, end + 1 - i, Link | Reference | Superscript,
                                              link("#fn:" + id)));
                        from = end + 1;
                        i = end;
                    }
                }
            }
        }
        flush(s.size());
        return out;
    }

public:
    /// The id Pandoc gives a heading without one (auto_identifiers): its letters and digits in lower case, "-" for
    /// spaces, nothing before the first letter.
    static std::string automaticId(std::string_view text) {
        std::string out;
        bool space = true;  // (the spaces before it are in it already)
        for (const char c: text) {
            const bool first = c == ' ' && !space;
            space = c == ' ';
            if (alnum(c) || c == '_' || c == '-' || c == '.') {
                out += static_cast<char>(static_cast<unsigned char>(c) < 0x80 ? std::tolower(static_cast<unsigned char>(c)) : c);
            } else if (first) {
                out += '-';
            }
        }
        size_t first = 0;
        while (first < out.size() && !(std::isalpha(static_cast<unsigned char>(out[first])) ||
                                       static_cast<unsigned char>(out[first]) >= 0x80)) {
            ++first;
        }
        out.erase(0, first);
        while (!out.empty() && out.back() == '-') {
            out.pop_back();
        }
        return out.empty() ? "section" : out;
    }

private:
    Document& doc;
    std::shared_ptr<const Names> called = names();
    bool tight = false;       // in a tight list
    bool htmlFigure = false;  // between a <figure> and its </figure>
    std::string_view source;
    const Numbers& n;
    Counters counters;
    std::set<std::string> defined;             ///< the footnotes whose text is here
    std::map<std::string, std::string> notes;  ///< their numbers
    std::set<std::string> used;                ///< the footnotes used before
};

/// Whether the front matter has `numbersections: true`.
bool wantsNumbers(std::string_view matter) {
    for (size_t at = 0; at < matter.size(); at = nextLine(matter, at)) {
        const std::string_view line = lineAt(matter, at);
        static constexpr std::string_view KEY = "numbersections:";
        if (line.substr(0, KEY.size()) == KEY) {
            std::string value(line.substr(KEY.size()));
            value.erase(std::remove_if(value.begin(), value.end(), [](unsigned char c) { return std::isspace(c); }), value.end());
            return value == "true" || value == "True" || value == "TRUE";
        }
        if (nextLine(matter, at) == at) {
            break;
        }
    }
    return false;
}

}  // namespace

void setNames(Names n) {
    Current& c = current();
    std::lock_guard lock(c.mutex);
    if (*c.names == n) {
        return;
    }
    c.names = std::make_shared<const Names>(std::move(n));
    ++c.generation;
}

std::shared_ptr<const Names> names() {
    Current& c = current();
    std::lock_guard lock(c.mutex);
    return c.names;
}

uint64_t namesGeneration() { return current().generation.load(); }

std::string namesIn(std::string_view source) {
    const auto n = names();
    if (*n == Names{} || !mayUse(source)) {
        return {};
    }
    std::string out;
    for (const Names::Word* w: {&n->figure, &n->equation, &n->table, &n->section}) {
        out += w->one + '\x1f' + w->several + '\x1f';
    }
    return out + n->figureTitle + '\x1f' + n->tableTitle;
}

bool inVault(std::string_view line) { return isSliceLine(line) && line.find(VAULT) != std::string_view::npos; }
bool hasLineBreaks(std::string_view line) { return isSliceLine(line) && line.find(LINES) != std::string_view::npos; }

bool mayUse(std::string_view s) {
    for (const std::string_view mark: {"{#", "[^", "numbersections", "@fig:", "@eq:", "@tbl:", "@sec:", "@Fig:", "@Eq:", "@Tbl:",
                                       "@Sec:"}) {
        if (s.find(mark) != std::string_view::npos) {
            return true;
        }
    }
    return false;
}

size_t frontMatterEnd(std::string_view s) {
    const auto isMark = [](std::string_view line, std::string_view mark) {
        return line.substr(0, 3) == mark && blank(line.substr(std::min<size_t>(3, line.size())));
    };
    const size_t start = s.substr(0, 3) == "\xEF\xBB\xBF" ? 3 : 0;
    if (!isMark(lineAt(s, start), "---")) {
        return 0;
    }
    size_t at = nextLine(s, start);
    const std::string_view first = lineAt(s, at);
    const size_t colon = first.find(':');
    if (colon == std::string_view::npos || colon == 0 || !alnum(first[0]) ||
        (colon + 1 < first.size() && first[colon + 1] != ' ' && first[colon + 1] != '\r') ||
        first.substr(0, colon).find_first_of(" \t") != std::string_view::npos) {
        return 0;
    }
    while (at < s.size()) {
        const std::string_view line = lineAt(s, at);
        const size_t next = nextLine(s, at);
        if (isMark(line, "---") || isMark(line, "...")) {
            return next;
        }
        at = next;
    }
    return 0;  // (not closed: no front matter)
}

std::string hideFootnotes(std::string_view source) {
    std::string out(source);
    for (size_t at = out.find("[^"); at != std::string::npos; at = out.find("[^", at + 1)) {
        const size_t end = noteEnd(out, at);
        if (end != std::string::npos && (at == 0 || out[at - 1] != '\\') && end + 1 <= out.size()) {
            out[at] = '%';
            out[end] = '%';
        }
    }
    return out;
}

void resolve(Document& doc, std::string_view source, const Numbers* given) {
    Numbers numbers = given ? *given : readNumbers(lineAt(source, 0));
    const auto matter = std::find_if(doc.root.children.begin(), doc.root.children.end(),
                                     [](const Block& b) { return b.kind == BlockKind::FrontMatter; });
    if (matter != doc.root.children.end()) {
        numbers.sections = numbers.sections ||
                           wantsNumbers(source.substr(matter->textBegin, matter->textEnd - matter->textBegin));
    }
    Resolver(doc, source, numbers).run();
    doc.alts.clear();
}

const Label* find(const std::vector<Label>& labels, std::string_view anchor) {
    const auto byId = [&](const std::string& id) -> const Label* {
        const Label* automatic = nullptr;
        for (const Label& l: labels) {
            if (l.id == id) {
                if (!l.automatic) {
                    return &l;
                }
                automatic = automatic ? automatic : &l;
            }
        }
        return automatic;
    };
    const std::string wanted(anchor.substr(anchor.substr(0, 1) == "#" ? 1 : 0));
    if (const Label* l = byId(wanted)) {
        return l;
    }
    // By its words, also of a heading that has an id of its own; GitHub leaves the "." out
    const auto words = [](std::string_view s) {
        std::string id = Resolver::automaticId(s);
        id.erase(std::remove(id.begin(), id.end(), '.'), id.end());
        id.erase(std::unique(id.begin(), id.end(), [](char a, char b) { return a == '-' && b == '-'; }), id.end());
        return id;
    };
    const std::string id = words(decoded(wanted));
    for (const Label& l: labels) {
        const bool heading = l.id.substr(0, 4) == "sec:" || (l.automatic && l.id.substr(0, 2) != "fn");
        if (heading && !l.text.empty() && words(l.text) == id) {
            return &l;
        }
    }
    return nullptr;
}

std::string_view typedReference(std::string_view before) {
    const size_t at = before.rfind('@');
    if (at == std::string_view::npos || (at > 0 && (alnum(before[at - 1]) || before[at - 1] == '\\'))) {
        return {};
    }
    for (const char c: before.substr(at + 1)) {
        if (!alnum(c) && std::string_view("_:.-/").find(c) == std::string_view::npos) {
            return {};
        }
    }
    return before.substr(at);
}

std::vector<Suggestion> complete(std::string_view source, std::string_view typed, size_t limit) {
    std::vector<Suggestion> begins;
    if (typed.empty() || source.find("{#") == std::string_view::npos) {
        return begins;
    }
    const auto lower = [](std::string_view s) {
        std::string out(s);
        std::transform(out.begin(), out.end(), out.begin(),
                       [](unsigned char c) { return static_cast<char>(c < 0x80 ? std::tolower(c) : c); });
        return out;
    };
    const std::string query = lower(typed.substr(1));
    std::vector<Suggestion> holds;
    const auto called = names();
    for (const Label& l: parse(source).labels) {
        const std::string_view kind = kindOf(l.id);
        if (l.automatic || kind.empty()) {
            continue;
        }
        const std::string id = lower(l.id);
        if (id == query) {
            return {};
        }
        const bool first = id.rfind(query, 0) == 0;
        if (first || id.find(query) != std::string::npos || lower(l.text).find(query) != std::string::npos) {
            (first ? begins : holds).push_back({l.id, wordOf(*called, kind).one + std::string(NBSP) + l.number, l.text});
        }
    }
    begins.insert(begins.end(), holds.begin(), holds.end());
    begins.resize(std::min(begins.size(), limit));
    return begins;
}

Text::Text(const std::string& source, bool vault, bool lineBreaks): used(mayUse(source)), source(source), size(source.size()) {
    numbers.vault = vault && obsidian::needsVault(source);
    numbers.lineBreaks = lineBreaks && obsidian::hasSingleLineBreak(source);
    if (!used) {
        return;
    }
    doc = parse(source);
    numbers.sections = doc.numberSections;
    for (const Label& l: doc.labels) {
        if (!l.automatic) {
            numbers.known.emplace(l.id, l.number);
        } else if (l.id.substr(0, 3) == "fn:") {
            numbers.known.emplace("^" + l.id.substr(3), l.number);
        }
    }
}

const Numbers* Text::at(size_t begin) {
    if (!used) {
        return numbers.vault || numbers.lineBreaks ? &numbers : nullptr;
    }
    numbers.counters = {};
    for (const Step& s: doc.steps) {
        if (s.offset >= begin) {
            break;
        }
        numbers.counters = s.after;
    }
    return &numbers;
}

std::string Text::withNumbers(const std::string& prefix, size_t begin, size_t end) const {
    Numbers n;
    const std::string_view part = std::string_view(source).substr(begin, end - begin);
    n.vault = numbers.vault && obsidian::needsVault(part);
    n.lineBreaks = numbers.lineBreaks && obsidian::hasSingleLineBreak(part);
    if (!n.vault && !n.lineBreaks && (!used || (begin == 0 && end >= size))) {
        return prefix;
    }
    // What it names and cannot number itself
    for (const Use& u: doc.uses) {
        if (u.offset < begin || u.offset >= end) {
            continue;
        }
        const auto known = numbers.known.find(u.id);
        const bool here = std::any_of(doc.labels.begin(), doc.labels.end(), [&](const Label& l) {
            return l.id == u.id && l.offset >= begin && l.offset < end;
        });
        if (known != numbers.known.end() && !here) {
            n.known.insert(*known);
        }
    }
    // Where its counting starts, if anything is numbered on it
    if (used && begin > 0 && std::any_of(doc.steps.begin(), doc.steps.end(),
                                 [&](const Step& s) { return s.offset >= begin && s.offset < end; })) {
        n.sections = numbers.sections;
        for (const Step& s: doc.steps) {
            if (s.offset < begin) {
                n.counters = s.after;
            }
        }
    }
    const std::string data = written(n);
    if (data.empty()) {
        return prefix;
    }
    if (prefix.empty()) {
        return std::string(FIRST.substr(0, FIRST.size() - 1)) + data + " -->\n";
    }
    std::string out = prefix;
    const size_t close = out.find(" -->");
    return close == std::string::npos ? out : out.insert(close, data);
}

std::string withoutNumbers(std::string_view prefix) {
    if (prefix.substr(0, FIRST.size()) == FIRST) {
        return std::string(prefix.substr(nextLine(prefix, 0)));
    }
    std::string out(prefix);
    for (const std::string_view name: {std::string_view(" num="), std::string_view(" ref="), VAULT, LINES}) {
        const size_t line = out.find('\n');
        const size_t at = out.find(name);
        if (at != std::string::npos && at < line) {
            out.erase(at, out.find(' ', at + 1) - at);
        }
    }
    return out;
}

}  // namespace xqt::md::refs
