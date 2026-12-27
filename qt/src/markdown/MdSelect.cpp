#include "MdSelect.h"

#include <algorithm>
#include <climits>
#include <cmath>

#include <glib.h>
#include <pango/pango.h>

#include "model/Text.h"

#include "MdBox.h"
#include "MdDocument.h"
#include "MdPaginate.h"

namespace xqt::md {

namespace {

constexpr double S = PANGO_SCALE;
/// How far beside a line a point is still on its text (points)
constexpr double BESIDE = 3;

/// Text that can be selected: not a list's marker, not the empty line at the end of a page of plain text
bool selectable(const Item& it) {
    return it.kind == Item::Kind::Text && it.layout && !it.marker && it.height > 0;
}
std::string_view laidText(const Item& it) { return pango_layout_get_text(it.layout.get()); }
int lengthOf(const Item& it) { return static_cast<int>(laidText(it).size()); }

const MathSpan* drawnFormulaAt(const Item& it, int index) {
    for (const MathSpan& m: it.maths) {
        if (m.error.empty() && index >= m.start && index < m.start + m.length) {
            return &m;
        }
    }
    return nullptr;
}
bool onPicture(const Item& it, int index) {
    return std::any_of(it.images.begin(), it.images.end(), [index](const ImageSpan& p) {
        return p.drawn && index >= p.start && index < p.start + p.length;
    });
}

/// The byte of an item's text at a point (box coordinates, moved into the item) and how many characters of it are
/// before the point.
std::pair<int, int> byteAt(const Item& it, double x, double y) {
    int index = 0;
    int trailing = 0;
    pango_layout_xy_to_index(it.layout.get(), static_cast<int>(std::clamp(x - it.x, 0.0, it.width) * S),
                             static_cast<int>(std::clamp(y - it.y, 0.0, std::max(it.height - 0.01, 0.0)) * S), &index,
                             &trailing);
    return {index, trailing};
}

/// The line of an item with a byte: its bytes [first, second).
std::pair<int, int> lineOf(const Item& it, int index) {
    int number = 0;
    pango_layout_index_to_line_x(it.layout.get(), index, false, &number, nullptr);
    const PangoLayoutLine* line = pango_layout_get_line_readonly(it.layout.get(), number);
    return line ? std::pair{line->start_index, line->start_index + line->length} : std::pair{index, index};
}

/// The word with a byte (or the one after the space there), else the character alone.
std::pair<int, int> wordOf(const Item& it, int index) {
    const std::string_view text = laidText(it);
    int n = 0;
    const PangoLogAttr* attrs = pango_layout_get_log_attrs_readonly(it.layout.get(), &n);
    const int chars = n - 1;  // (one attribute more than characters: the end)
    if (!attrs || chars <= 0) {
        return {index, index};
    }
    const auto byteOf = [&](int c) {
        return static_cast<int>(g_utf8_offset_to_pointer(text.data(), c) - text.data());
    };
    int at = std::min(static_cast<int>(g_utf8_pointer_to_offset(text.data(), text.data() + index)), chars - 1);
    int c = at;
    while (c < chars && attrs[c].is_white) {
        ++c;
    }
    if (c == chars) {
        for (c = at; c > 0 && attrs[c].is_white; --c) {}
    }
    if (const MathSpan* m = drawnFormulaAt(it, byteOf(c))) {
        return {m->start, m->start + m->length};
    }
    int from = c;
    while (from >= 0 && !attrs[from].is_word_start && !attrs[from].is_word_end) {
        --from;
    }
    const bool word = from >= 0 && attrs[from].is_word_start;
    if (!word) {
        for (from = c; from > 0 && !attrs[from].is_cursor_position; --from) {}
    }
    int to = c + 1;
    while (to < chars && !(word ? attrs[to].is_word_end : attrs[to].is_cursor_position)) {
        ++to;
    }
    // (Pango ends a word at an apostrophe: "don't" is one)
    const auto apostrophe = [&](int at) {
        const gunichar ch = g_utf8_get_char(text.data() + byteOf(at));
        return ch == '\'' || ch == 0x2019;
    };
    while (word && to + 1 < chars && apostrophe(to) && attrs[to + 1].is_word_start) {
        for (to += 2; to < chars && !attrs[to].is_word_end; ++to) {}
    }
    while (word && from >= 2 && apostrophe(from - 1) && attrs[from - 1].is_word_end) {
        for (from -= 2; from > 0 && !attrs[from].is_word_start; --from) {}
    }
    return {byteOf(from), byteOf(to)};
}

/// The text of bytes [from, to) of an item: a formula as it is written, a picture left out.
std::string textOf(const Item& it, int from, int to) {
    const std::string_view text = laidText(it);
    std::string out;
    for (int i = from; i < to;) {
        if (const MathSpan* m = drawnFormulaAt(it, i)) {
            const char* mark = m->display ? "$$" : "$";
            out += mark + m->tex + mark;
            i = m->start + m->length;
            continue;
        }
        const int next = std::min(to, i + g_utf8_skip[static_cast<unsigned char>(text[static_cast<size_t>(i)])]);
        const std::string_view c = text.substr(static_cast<size_t>(i), static_cast<size_t>(next - i));
        if (c == "\u2028" || c == "\u2029") {
            out += '\n';  // (a line break of a paragraph)
        } else if (!onPicture(it, i)) {
            out += c;
        }
        i = next;
    }
    return out;
}

/// The marker in front of an item, if it is the first text of a list's item: "• ", "2. ", "[x] ".
std::string markerOf(const Layout& layout, const Item& it) {
    PangoRectangle first;
    pango_layout_index_to_pos(it.layout.get(), 0, &first);
    const double top = it.y;
    const double bottom = it.y + first.height / S;
    // (the nearest one to its left on its first line: the items around it have theirs further left)
    double nearest = -1;
    std::string marker;
    for (const Item& m: layout.items) {
        const double middle = m.y + m.height / 2;
        if (m.marker && m.layout && m.x < it.x && m.x > nearest && middle > top && middle < bottom) {
            nearest = m.x;
            marker = std::string(laidText(m)) + " ";
        }
    }
    for (const Layout::CheckBox& box: layout.checkBoxes) {
        const double middle = box.y + box.size / 2;
        if (box.x < it.x && box.x > nearest && middle > top && middle < bottom) {
            nearest = box.x;
            marker = box.checked ? "[x] " : "[ ] ";
        }
    }
    // Only its first text: another text between the two (a cell of a table) has it already
    for (const Item& other: layout.items) {
        if (&other != &it && selectable(other) && other.x < it.x && other.x > nearest && other.y < bottom &&
            other.y + other.height > top) {
            return {};
        }
    }
    return marker;
}

/// Where the lines end that a page repeats from the one before (the comment, a table's header): a source offset
size_t repeatedUntil(std::string_view source) {
    const size_t eol = source.find('\n');
    if (!continues(source) || eol == std::string_view::npos ||
        source.substr(0, eol).find(" table") == std::string_view::npos) {
        return 0;
    }
    const size_t header = source.find('\n', eol + 1);
    return header == std::string_view::npos ? 0 : header;
}

}  // namespace

std::optional<TextPlace> placeNear(const Text& text, double x, double y) {
    const auto& shift = text.getTransformation().shift;
    x -= shift.x;
    y -= shift.y;
    const Layout& layout = shownLayout(text);
    std::optional<size_t> best;
    double distance = 0;
    for (size_t i = 0; i < layout.items.size(); ++i) {
        const Item& it = layout.items[i];
        if (!selectable(it)) {
            continue;
        }
        const double dy = std::max({it.y - y, y - it.y - it.height, 0.0});
        const double dx = std::max({it.x - x, x - it.x - it.width, 0.0});
        const double d = dy * 1000 + dx;  // (the line first)
        if (!best || d < distance) {
            best = i;
            distance = d;
        }
    }
    if (!best) {
        return std::nullopt;
    }
    const Item& it = layout.items[*best];
    auto [index, trailing] = byteAt(it, x, y);
    // After the character when the point is on its second half
    const std::string_view laid = laidText(it);
    for (; trailing > 0 && index < static_cast<int>(laid.size()); --trailing) {
        index += g_utf8_skip[static_cast<unsigned char>(laid[static_cast<size_t>(index)])];
    }
    return TextPlace{*best, std::min(index, lengthOf(it))};
}

std::optional<TextRange> wordAt(const Text& text, double x, double y, bool wholeLine) {
    const auto& shift = text.getTransformation().shift;
    x -= shift.x;
    y -= shift.y;
    const Layout& layout = shownLayout(text);
    for (size_t i = 0; i < layout.items.size(); ++i) {
        const Item& it = layout.items[i];
        if (!selectable(it) || lengthOf(it) == 0 || y < it.y || y > it.y + it.height) {
            continue;
        }
        const int index = std::min(byteAt(it, x, y).first, lengthOf(it) - 1);
        const auto line = lineOf(it, index);
        const auto drawn = textRects(it, line.first, line.second);
        if (drawn.empty() || x < drawn.front().x - BESIDE || x > drawn.front().x + drawn.front().width + BESIDE ||
            onPicture(it, index)) {
            continue;
        }
        const auto [from, to] = wholeLine ? line : wordOf(it, index);
        if (from < to) {
            return TextRange{{i, from}, {i, to}};
        }
    }
    return std::nullopt;
}

std::optional<TextRange> allOf(const Text& text) {
    const Layout& layout = shownLayout(text);
    const bool plain = isPlain(text.getText());
    std::optional<TextRange> all;
    for (size_t i = 0; i < layout.items.size(); ++i) {
        // (a plain text's or a source's empty lines are of it, also at a page's start and end)
        if (const Item& it = layout.items[i]; selectable(it) && (lengthOf(it) > 0 || plain)) {
            all = TextRange{all ? all->first : TextPlace{i, 0}, {i, lengthOf(it)}};
        }
    }
    return all;
}

std::vector<Rect> placeRects(const Text& text, const TextRange& range) {
    const auto& shift = text.getTransformation().shift;
    const Layout& layout = shownLayout(text);
    std::vector<Rect> out;
    for (size_t i = range.first.item; i <= range.second.item && i < layout.items.size(); ++i) {
        const Item& it = layout.items[i];
        if (!selectable(it)) {
            continue;
        }
        const int from = i == range.first.item ? range.first.index : 0;
        const int to = std::min(i == range.second.item ? range.second.index : INT_MAX, lengthOf(it));
        for (const Rect& r: textRects(it, from, to)) {
            out.push_back({r.x + shift.x, r.y + shift.y, r.width, r.height});
        }
    }
    return out;
}

std::string copiedText(const Text& text, const TextRange& range, bool markers, bool continues) {
    const Layout& layout = shownLayout(text);
    const std::string source = text.getText();
    const bool plain = isPlain(source);
    std::optional<double> repeatedRow;  // (the header a page repeats: its cells are on one line)
    for (const size_t until = continues ? repeatedUntil(source) : 0; const Item& it: layout.items) {
        if (std::any_of(it.sources.begin(), it.sources.end(),
                        [until](const SourceMap& m) { return m.source != NO_SOURCE && m.source < until; })) {
            repeatedRow = it.y;
        }
    }
    std::string out;
    const Item* before = nullptr;
    for (size_t i = range.first.item; i <= range.second.item && i < layout.items.size(); ++i) {
        const Item& it = layout.items[i];
        if (!selectable(it) || (repeatedRow && it.y == *repeatedRow)) {
            continue;
        }
        const int from = std::min(i == range.first.item ? range.first.index : 0, lengthOf(it));
        const int to = std::min(i == range.second.item ? range.second.index : INT_MAX, lengthOf(it));
        const bool cell = before && before->block == it.block && before->y == it.y && before->x < it.x;
        if (before) {
            out += cell ? "\t" : plain || before->block == it.block ? "\n" : "\n\n";
        }
        if (markers && from == 0) {
            out += markerOf(layout, it);
        }
        out += textOf(it, from, to);
        before = &it;
    }
    return out;
}

std::string betweenPages(std::string_view source, std::string_view next) {
    const std::string_view kind = next.substr(0, next.find('\n'));
    const auto is = [kind](std::string_view k) { return kind.find(k) != std::string_view::npos; };
    if (!continues(next) || is(" block")) {
        return "\n\n";
    }
    if (is(" plain")) {
        return !source.empty() && source.back() == '\n' ? "\n" : "";  // (else a long line, wrapped)
    }
    if (is(" p ")) {
        return !source.empty() && g_ascii_isspace(source.back()) ? " " : "";
    }
    return "\n";
}

}  // namespace xqt::md
