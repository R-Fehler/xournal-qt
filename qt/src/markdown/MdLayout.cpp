#include "MdLayout.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>

#include <pango/pangocairo.h>

#include "util/StringUtils.h"

#include "EmojiData.h"
#include "EmojiFont.h"
#include "MdHighlight.h"
#include "MdImages.h"
#include "MdMath.h"
#include "MdObsidian.h"
#include "MdRaw.h"
#include "MdReferences.h"
#include "MdText.h"

namespace xqt::md {

namespace {

constexpr Color LINK_COLOR(0x1a, 0x5f, 0xd8);  // (as the links in upstream's TextView)
constexpr Color CODE_BACKGROUND(0xf3, 0xf4, 0xf6);
constexpr Color INLINE_CODE_BACKGROUND(0xeb, 0xed, 0xf0);
constexpr Color RULE_COLOR(0xd0, 0xd7, 0xde);
constexpr Color MUTED(0x57, 0x60, 0x6a);
constexpr Color TABLE_HEADER_BACKGROUND(0xf6, 0xf8, 0xfa);
constexpr Color MARKER(0x9a, 0xa0, 0xa6);
constexpr Color MATH_ERROR(0xc6, 0x28, 0x28);  // (a formula that cannot be laid out: its source)
constexpr Color IMAGE_ERROR(0xc6, 0x28, 0x28);  // (the path of a picture that is not there)
constexpr Color IMAGE_ERROR_BACKGROUND(0xfd, 0xec, 0xea);
constexpr Color BUTTON_BACKGROUND(0xe3, 0xec, 0xfb);  // ("Load image" of a web picture)
constexpr Color HIGHLIGHT_BACKGROUND(0xff, 0xf1, 0x9c);  // (<mark>)

constexpr double LINE_SPACING = 1.25;
constexpr double CODE_LINE_SPACING = 1.15;
constexpr double PLAIN_LINE_SPACING = 1.2;
/// <sub> and <sup>: their size and how far below and above the line they are (of the text's size), as TeX's.
constexpr double SCRIPT_SCALE = 0.7;
constexpr double SUBSCRIPT_DROP = 0.16;
constexpr double SUPERSCRIPT_RISE = 0.36;
/// The text of a caption (of the body's size).
constexpr double CAPTION_SCALE = 0.92;
/// The text of a footnote.
constexpr double FOOTNOTE_SCALE = 0.85;

guint16 u16(uint8_t c) { return static_cast<guint16>(c * 257); }

/// The character a formula takes in the text (the Unicode object replacement character), drawn as the formula.
constexpr std::string_view FORMULA_CHAR = "\xef\xbf\xbc";
/// Space above and below a display formula (em of the text).
constexpr double DISPLAY_PAD = 0.3;
/// Formulas are drawn this much bigger than the text around: Latin Modern's letters are smaller than a sans text's of
/// the same size (its x-height is 0.43 em, DejaVu Sans' 0.55 em). KaTeX does the same (1.21).
constexpr double MATH_SCALE = 1.2;

/// What a shape attribute carries: a formula, its size and where in its room it is drawn; or a picture and its size.
struct FormulaShape {
    std::shared_ptr<const math::Formula> formula;
    double size = 12;
    double dx = 0;
    // a picture (qt/docs/features/md-images.md)
    bool isImage = false;
    images::Info image;
    double width = 0;
    double height = 0;
    double ascent = 0;  ///< above the baseline
};
/// Pango draws a shape at the current point (its baseline's left end): the formula, or the picture. `doPath`: the
/// outlines only (a picture has none).
void drawFormulaShape(cairo_t* cr, PangoAttrShape* attr, gboolean doPath, gpointer) {
    const auto* shape = static_cast<const FormulaShape*>(attr->data);
    if (!shape) {
        return;
    }
    double x = 0;
    double y = 0;
    cairo_get_current_point(cr, &x, &y);
    if (shape->isImage) {
        if (!doPath) {
            images::draw(cr, shape->image, x + shape->dx, y - shape->ascent, shape->width, shape->height);
            cairo_move_to(cr, x, y);  // (the picture's clip and paint leave no current point)
        }
        return;
    }
    if (shape->formula) {
        math::draw(cr, *shape->formula, x + shape->dx, y, shape->size, doPath);
    }
}

/// The Pango context of this thread. The font options make the layout independent of the zoom it is drawn at.
PangoContext* context() {
    static thread_local xoj::util::GObjectSPtr<PangoContext> ctx;
    if (!ctx) {
        ctx.reset(pango_font_map_create_context(pango_cairo_font_map_get_default()), xoj::util::adopt);
        cairo_font_options_t* options = cairo_font_options_create();
        cairo_font_options_set_hint_metrics(options, CAIRO_HINT_METRICS_OFF);
        cairo_font_options_set_hint_style(options, CAIRO_HINT_STYLE_NONE);
        pango_cairo_context_set_font_options(ctx.get(), options);
        cairo_font_options_destroy(options);
        pango_context_set_round_glyph_positions(ctx.get(), false);
        pango_cairo_context_set_shape_renderer(ctx.get(), drawFormulaShape, nullptr, nullptr);
    }
    return ctx.get();
}

void insert(PangoAttrList* list, PangoAttribute* a, size_t from, size_t to) {
    a->start_index = static_cast<guint>(from);
    a->end_index = static_cast<guint>(to);
    pango_attr_list_insert(list, a);
}

struct TextOptions {
    double size = 12;
    bool bold = false;
    bool mono = false;
    double width = -1;  ///< wrap width (points); -1: no wrapping
    double lineSpacing = LINE_SPACING;
    PangoAlignment align = PANGO_ALIGN_LEFT;
    bool blockImage = false;  ///< the text is a picture alone: as wide as the column (qt/docs/features/md-images.md)
};

/// A paragraph's text that is one picture alone (and blanks): a block image.
bool isImageOnly(const std::vector<Run>& runs) {
    int pictures = 0;
    for (const Run& r: runs) {
        if (r.flags & Image) {
            ++pictures;
        } else if (r.text.find_first_not_of(" \t\n\r") != std::string::npos) {
            return false;
        }
    }
    return pictures == 1;
}

/// The size a picture is drawn at (points) and how far it goes below the baseline: a block image as its natural
/// size (96 dpi), smaller to the column's width and no higher than MAX_BLOCK_ASPECT times it; one in a line of text
/// as high as the line, never bigger than its natural size.
struct PictureSize {
    double width = 0;
    double height = 0;
    double descent = 0;
};
PictureSize pictureSize(const images::Info& info, const Run& r, double fontSize, double column, bool block) {
    PictureSize p;
    double naturalW = info.width * images::POINTS_PER_PIXEL;
    double naturalH = info.height * images::POINTS_PER_PIXEL;
    if (r.imageWidth > 0 && naturalW > 0) {  // (its size is written beside it: also in a line of text)
        const double w = r.imageWidth * images::POINTS_PER_PIXEL;
        naturalH = r.imageHeight > 0 ? r.imageHeight * images::POINTS_PER_PIXEL : naturalH * w / naturalW;
        naturalW = w;
    }
    if (naturalW <= 0 || naturalH <= 0) {
        return p;
    }
    p.width = naturalW;
    p.height = naturalH;
    if (!block && r.imageWidth == 0) {
        p.height = std::min(naturalH, fontSize * 1.2);
        p.width = naturalW * p.height / naturalH;
    }
    const double maxW = column > 0 ? column - 0.01 : naturalW;
    if (p.width > maxW) {
        p.height *= maxW / p.width;
        p.width = maxW;
    }
    if (block || r.imageWidth < 0) {
        const double maxH = (column > 0 ? column : naturalW) * images::MAX_BLOCK_ASPECT;
        if (p.height > maxH) {
            p.width *= maxH / p.height;
            p.height = maxH;
        }
    }
    if (!block) {
        p.descent = std::min(0.22 * fontSize, 0.25 * p.height);
    }
    return p;
}

/// The size of a run's text in a text of a size: its <span style="font-size: …">, smaller as a sub- or superscript.
double sizeOf(const Run& r, double textSize) {
    const double size = (r.size.points > 0 ? r.size.points : textSize) * r.size.scale;
    return r.flags & (Subscript | Superscript) ? size * SCRIPT_SCALE : size;
}

struct Ctx {
    Color color;
    bool tight = false;  ///< in a tight list: no space between paragraphs
    int depth = 0;       ///< list nesting
};

double pangoWidth(PangoLayout* l) {
    PangoRectangle logical;
    pango_layout_get_extents(l, nullptr, &logical);
    return logical.width / static_cast<double>(PANGO_SCALE);
}
/// Where its text ends on the right (a centered text starts to the right of the layout's left end).
double pangoRight(PangoLayout* l) {
    PangoRectangle logical;
    pango_layout_get_extents(l, nullptr, &logical);
    return (logical.x + logical.width) / static_cast<double>(PANGO_SCALE);
}
double pangoHeight(PangoLayout* l) {
    PangoRectangle logical;
    pango_layout_get_extents(l, nullptr, &logical);
    return logical.height / static_cast<double>(PANGO_SCALE);
}
double baseline(PangoLayout* l) { return pango_layout_get_baseline(l) / static_cast<double>(PANGO_SCALE); }

/// The widest piece of a laid out text that a line cannot break inside (`chars`: one character, else one word, as
/// UAX #14 says where a line may break), without the blanks at its end: a browser's min-content width of the text.
/// A formula or a picture is a piece of its own, as wide as it is drawn.
double widestPiece(PangoLayout* l, bool chars) {
    const char* text = pango_layout_get_text(l);
    int n = 0;
    const PangoLogAttr* attrs = pango_layout_get_log_attrs_readonly(l, &n);  // (one per character, and the end)
    double widest = 0;
    int pieceStart = 0;  // (bytes)
    int lastInk = -1;    // the last character of the piece that is not blank
    const char* p = text;
    for (int i = 0; i < n; ++i) {
        const int at = static_cast<int>(p - text);
        const bool end = i == n - 1;
        if (i > 0 && (end || (chars ? attrs[i].is_cursor_position : attrs[i].is_line_break))) {
            if (lastInk >= 0) {
                int line0 = 0;
                int line1 = 0;
                int x0 = 0;
                int x1 = 0;
                pango_layout_index_to_line_x(l, pieceStart, false, &line0, &x0);
                pango_layout_index_to_line_x(l, lastInk, true, &line1, &x1);
                if (line0 == line1) {
                    widest = std::max(widest, std::abs(x1 - x0) / static_cast<double>(PANGO_SCALE));
                }
            }
            pieceStart = at;
            lastInk = -1;
        }
        if (end || *p == '\0') {
            break;
        }
        if (!attrs[i].is_white) {
            lastInk = at;
        }
        p = g_utf8_next_char(p);
    }
    return widest;
}

/// A laid out text and where its links are.
struct Laid {
    xoj::util::GObjectSPtr<PangoLayout> layout;
    std::vector<LinkSpan> links;
    std::vector<SourceMap> sources;
    std::vector<MathSpan> maths;
    std::vector<ImageSpan> images;
    bool cached = false;  ///< taken from LayoutCache
    PangoLayout* get() const { return layout.get(); }
};

/// The Pango layouts made last on this thread, by their text, formatting and options (never changed once made:
/// items share them). Two generations: when the newer one is full, the older one goes (the layouts still used by
/// laid out texts stay alive with them).
class LayoutCache {
public:
    static constexpr size_t GENERATION = 1500;
    xoj::util::GObjectSPtr<PangoLayout> find(const std::string& key) {
        if (auto it = now.find(key); it != now.end()) {
            return it->second;
        }
        if (auto it = before.find(key); it != before.end()) {
            auto l = it->second;
            put(key, l);  // (still used: into the newer generation)
            return l;
        }
        return {};
    }
    void put(std::string key, xoj::util::GObjectSPtr<PangoLayout> l) {
        if (now.size() >= GENERATION) {
            before = std::move(now);
            now.clear();
        }
        now.emplace(std::move(key), std::move(l));
    }

private:
    std::unordered_map<std::string, xoj::util::GObjectSPtr<PangoLayout>> now, before;
};
LayoutCache& layoutCache() {
    static thread_local LayoutCache cache;
    return cache;
}

class Layouter {
public:
    Layouter(const Style& style, std::string_view source, size_t active): st(style), source(source), active(active) {}

    Layout run(const Document& doc) {
        if (doc.plain) {
            shortcodes = false;  // (a plain text is shown as it is)
            return runPlain(doc);
        }
        out.links = doc.links;
        out.wikiLinks = doc.wikiLinks;
        const auto& blocks = doc.root.children;
        out.blocks.resize(blocks.size());
        continuedListStart = continuationStart(doc);
        Ctx c;
        c.color = st.color;
        // Editing: the block with the cursor (or the blank lines after it) is laid out as its source
        size_t rawBlockIndex = blocks.size();
        size_t rawEnd = source.size();
        if (active != NO_SOURCE) {
            const auto spans = topLevelSpans(source, doc);
            for (size_t i = 0; i < spans.size(); ++i) {
                if (spans[i].begin <= active || i == 0) {
                    rawBlockIndex = i;
                    rawEnd = i + 1 < spans.size() ? spans[i + 1].begin : source.size();
                }
            }
            if (blocks.empty()) {
                rawBlock(nullptr, 0, source.size(), c);  // (an empty text: a line for the cursor)
            } else {
                // (blank lines before the first block are its; the line with a page's numbers is not to be seen)
                const size_t lead = source.substr(0, refs::FIRST.size()) == refs::FIRST ? text::nextLine(source, 0) : 0;
                if (lead > 0 && rawBlockIndex == 0 && blocks.size() > 1) {
                    rawBlockIndex = 1;
                    rawEnd = spans.size() > 2 ? spans[2].begin : source.size();
                }
                if (rawBlockIndex == (lead > 0 ? 1U : 0U)) {
                    rawSpan = {lead, spans[rawBlockIndex].end};
                } else {
                    rawSpan = spans[rawBlockIndex];
                }
            }
        }
        for (size_t i = 0; i < blocks.size(); ++i) {
            top = i;
            current = {};
            const size_t first = out.items.size();
            if (i == rawBlockIndex && afterClosedCode(blocks[i])) {
                // The cursor on the lines after a closed code block: the code is done (drawn as code), the cursor's
                // line is where the next paragraph goes
                block(blocks[i], 0, st.width, c);
                rawBlock(nullptr, text::lineStart(source, active), rawEnd, c);
            } else if (i == rawBlockIndex) {
                rawBlock(&blocks[i], rawSpan.begin, rawEnd, c);
            } else {
                block(blocks[i], 0, st.width, c);
            }
            Layout::Extent e{y, y};
            if (out.items.size() > first) {
                e = {out.items[first].y, out.items[first].y};
                for (size_t k = first; k < out.items.size(); ++k) {
                    const Item& it = out.items[k];
                    e.top = std::min({e.top, it.y, it.y + (it.kind == Item::Kind::Line ? it.height : 0)});
                    e.bottom = std::max(e.bottom, it.y + std::max(it.height, 0.0));
                }
            }
            e.item = current.item;
            e.parts = std::move(current.parts);
            out.blocks[i] = std::move(e);
        }
        out.height = y;
        return std::move(out);
    }

private:
    /// A plain text (Document::plain): its lines one below the other, as they are (wrapped at the box's width), in
    /// the box's font. The line with the cursor is the raw item (its text is exactly its source). The source of a
    /// Markdown text (Document::raw) has its colours.
    Layout runPlain(const Document& doc) {
        const auto& blocks = doc.root.children;
        out.blocks.resize(blocks.size());
        raw::Drawn drawn;
        const std::vector<CodeSpan>& colours = drawn.colours;
        if (doc.raw) {
            std::string slice;  // (the layout may be made without the source: its lines are all of it)
            for (const Block& b: blocks) {
                slice += (slice.empty() ? "" : "\n") + plainText(b);
            }
            drawn = raw::drawn(slice);
            out.links = drawn.links;
            out.wikiLinks = drawn.wikiLinks;
        }
        size_t colour = 0;  // (the first one that ends after the line's begin)
        for (size_t i = 0; i < blocks.size(); ++i) {
            top = i;
            const Block& b = blocks[i];
            if (b.kind != BlockKind::Paragraph) {
                out.blocks[i] = {y, y};  // (the marker line: not shown)
                continue;
            }
            std::vector<Run> runs = b.runs;
            for (Run& r: runs) {
                r.flags = 0;
            }
            std::vector<CodeSpan> line;
            const int from = static_cast<int>(b.textBegin);
            const int to = static_cast<int>(b.textEnd);
            while (colour < colours.size() && colours[colour].start + colours[colour].length <= from) {
                ++colour;
            }
            for (size_t k = colour; k < colours.size() && colours[k].start < to; ++k) {
                CodeSpan s = colours[k];
                const int end = std::min(s.start + s.length, to);
                s.start = std::max(s.start, from);
                s.length = end - s.start;
                s.start -= from;
                line.push_back(s);
            }
            auto l = text(runs, {st.size, false, false, st.width, PLAIN_LINE_SPACING}, line);
            const double h = pangoHeight(l.get());
            const size_t index = addText(std::move(l), 0, y, st.color);
            for (const raw::LinkPlace& p: drawn.places) {
                if (p.begin < b.textEnd && p.end > b.textBegin) {
                    out.items[index].links.push_back({static_cast<int>(std::max(p.begin, b.textBegin)) - from,
                                                      static_cast<int>(std::min(p.end, b.textEnd)) - from, p.link});
                }
            }
            out.blocks[i] = {y, y + h, static_cast<int>(index), {}};
            const size_t next = i + 1 < blocks.size() ? blocks[i + 1].textBegin : NO_SOURCE;
            const bool withCursor = active != NO_SOURCE && active >= b.textBegin && active < next;
            if (withCursor) {
                out.rawItem = static_cast<int>(index);
                out.rawBegin = b.textBegin;
                out.rawEnd = b.textEnd;
            }
            // The empty line after the last line break takes no room unless the cursor is on it (a page that ends
            // with a line break is not a line longer)
            const bool emptyLast = i + 1 == blocks.size() && i > 1 && b.textBegin == b.textEnd;
            if (emptyLast && !withCursor) {
                out.items[index].height = 0;
                out.blocks[i] = {y, y, static_cast<int>(index), {}};
                continue;
            }
            y += h;
        }
        out.height = y;
        return std::move(out);
    }

    // --- vertical spacing: the space between two blocks is the larger of their margins (as in CSS) -------------
    void margin(double m) { pending = std::max(pending, m); }
    /// Content goes at y now: after the pending space, unless it is the first thing (of the box or a container).
    void open() {
        if (!atTop) {
            y += pending;
        }
        pending = 0;
        atTop = false;
    }

    Laid text(const std::vector<Run>& given, const TextOptions& o, const std::vector<CodeSpan>& code = {}) {
        // A formula's source can come in several runs (a line break in it): one run each, drawn as one
        std::vector<Run> merged;
        if (!mathAsSource && std::any_of(given.begin(), given.end(), [](const Run& r) { return r.flags & Math; })) {
            merged = mergedFormulas(given);
        }
        // Shortcodes (":smile:") are shown as their emoji: in text shown formatted, not in code (o.mono: a code or
        // HTML block) and not in the block being written (mathAsSource), which shows its source
        if (shortcodes && !mathAsSource && !o.mono) {
            if (auto e = withEmoji(merged.empty() ? given : merged)) {
                merged = std::move(*e);
            }
        }
        const std::vector<Run>& runs = merged.empty() ? given : merged;
        // The Pango layout of the same text with the same formatting is taken again (LayoutCache): while typing,
        // only the block that changed is shaped anew (a long text on one continuous page)
        std::string key;
        key.reserve(64);
        const auto add = [&key](const void* p, size_t n) { key.append(static_cast<const char*>(p), n); };
        add(&o.size, sizeof o.size);
        add(&o.width, sizeof o.width);
        add(&o.lineSpacing, sizeof o.lineSpacing);
        const char flags[] = {static_cast<char>(o.bold), static_cast<char>(o.mono), static_cast<char>(o.align),
                              static_cast<char>(mathAsSource), static_cast<char>(o.blockImage)};
        add(flags, sizeof flags);
        key += st.family;
        key += '\0';
        key += st.monoFamily;
        key += '\0';
        // (a picture: the file it is and its size, which the shape is made for)
        std::vector<images::Info> pictures(runs.size());
        for (size_t k = 0; k < runs.size(); ++k) {
            const Run& r = runs[k];
            const uint32_t n = static_cast<uint32_t>(r.text.size());
            add(&n, sizeof n);
            add(&r.flags, sizeof r.flags);
            if (r.flags & Styled) {
                add(&r.color, sizeof r.color);
                add(&r.size.points, sizeof r.size.points);
                add(&r.size.scale, sizeof r.size.scale);
            }
            key += r.text;
            if (!r.number.empty()) {
                key += '\0';
                key += r.number;
                key += '\0';
            }
            if (drawsPicture(r)) {
                pictures[k] = images::info(out.links[static_cast<size_t>(r.link)]);
                key += '\0';
                key += out.links[static_cast<size_t>(r.link)];
                key += '\0';
                key += std::to_string(static_cast<int>(pictures[k].state));
                key += pictures[k].stamp;
                key += '\0';
                add(&r.imageWidth, sizeof r.imageWidth);
                add(&r.imageHeight, sizeof r.imageHeight);
            }
        }
        for (const CodeSpan& c: code) {
            add(&c.start, sizeof c.start);
            add(&c.length, sizeof c.length);
            add(&c.color, sizeof c.color);
            const char b[] = {static_cast<char>(c.bold), static_cast<char>(c.italic)};
            add(b, sizeof b);
        }
        Laid laid = makeText(runs, o, code, layoutCache().find(key), pictures);
        if (!laid.cached) {
            layoutCache().put(std::move(key), laid.layout);
        }
        return laid;
    }

    /// The runs with each known shortcode (":smile:") in their text as a run of its own, its emoji, which stands for
    /// the shortcode's source as an entity does (a place in it is the whole of it). Only text that is its source as
    /// it is (not code, formulas, HTML or entities), and consecutive runs of the same formatting taken together (md4c
    /// may give a text in parts). Nothing if there is no shortcode.
    static std::optional<std::vector<Run>> withEmoji(const std::vector<Run>& runs) {
        const auto plain = [](const Run& r) {
            return !(r.flags & (Code | Math | Html | Marker)) && r.source != NO_SOURCE &&
                   r.sourceLength == r.text.size() && r.text.find(':') != std::string::npos;
        };
        if (std::none_of(runs.begin(), runs.end(), plain)) {
            return std::nullopt;
        }
        std::vector<Run> out;
        out.reserve(runs.size() + 2);
        bool found = false;
        for (size_t i = 0; i < runs.size();) {
            if (!(runs[i].flags & (Code | Math | Html | Marker)) && runs[i].source != NO_SOURCE &&
                runs[i].sourceLength == runs[i].text.size()) {
                Run joined = runs[i];
                size_t j = i + 1;
                for (; j < runs.size(); ++j) {
                    const Run& r = runs[j];
                    if (r.flags != joined.flags || r.link != joined.link || r.source != joined.source + joined.sourceLength ||
                        r.sourceLength != r.text.size()) {
                        break;
                    }
                    joined.text += r.text;
                    joined.sourceLength += r.sourceLength;
                }
                const auto codes = emoji::findShortcodes(joined.text);
                if (codes.empty()) {
                    out.insert(out.end(), runs.begin() + static_cast<std::ptrdiff_t>(i),
                               runs.begin() + static_cast<std::ptrdiff_t>(j));
                    i = j;
                    continue;
                }
                found = true;
                size_t at = 0;
                auto piece = [&](size_t from, size_t to, std::string_view shown) {
                    if (to <= from) {
                        return;
                    }
                    Run r = joined;
                    r.text = shown.empty() ? joined.text.substr(from, to - from) : std::string(shown);
                    r.source = joined.source + from;
                    r.sourceLength = to - from;
                    out.push_back(std::move(r));
                };
                for (const emoji::Shortcode& c: codes) {
                    piece(at, c.at, {});
                    piece(c.at, c.at + c.length, c.emoji);
                    at = c.at + c.length;
                }
                piece(at, joined.text.size(), {});
                i = j;
                continue;
            }
            out.push_back(runs[i]);
            ++i;
        }
        if (!found) {
            return std::nullopt;
        }
        return out;
    }

    /// Consecutive runs of a formula as one run: its whole source.
    static std::vector<Run> mergedFormulas(const std::vector<Run>& runs) {
        std::vector<Run> out;
        out.reserve(runs.size());
        for (const Run& r: runs) {
            const uint32_t kind = Math | DisplayMath;
            if (!out.empty() && (r.flags & Math) && (out.back().flags & kind) == (r.flags & kind) &&
                out.back().link == r.link) {
                Run& m = out.back();
                m.text += r.text;
                m.number = r.number;
                // (from its first to its last text in the source: the line breaks md4c gives are made up)
                if (r.source != NO_SOURCE && m.source == NO_SOURCE) {
                    m.source = r.source;
                    m.sourceLength = r.sourceLength;
                } else if (r.source != NO_SOURCE && r.source >= m.source) {
                    m.sourceLength = r.source + r.sourceLength - m.source;
                }
                continue;
            }
            out.push_back(r);
        }
        return out;
    }

    /// The layout of a text (`cached`: the same one made before; only the links, sources and formulas are made here).
    /// A run of a picture that is shown as one (not in the block being written, which shows its source).
    bool drawsPicture(const Run& r) const {
        return (r.flags & Image) && !mathAsSource && r.link >= 0 && static_cast<size_t>(r.link) < out.links.size();
    }

    Laid makeText(const std::vector<Run>& runs, const TextOptions& o, const std::vector<CodeSpan>& code,
                  xoj::util::GObjectSPtr<PangoLayout> cached, const std::vector<images::Info>& pictures) {
        // The text, where each run is in it, its links and formulas
        std::string s;
        std::vector<LinkSpan> links;
        std::vector<SourceMap> sources;
        std::vector<MathSpan> maths;
        std::vector<ImageSpan> pictureSpans;
        struct Shape {
            size_t from = 0;
            FormulaShape shape;
            double width = 0;
            double ascent = 0;
            double descent = 0;
        };
        std::vector<Shape> shapes;
        /// Parts of a picture that is not drawn: its path (red), its "Load image" button
        struct Decoration {
            size_t from = 0;
            size_t to = 0;
            bool button = false;
        };
        std::vector<Decoration> decorations;
        std::vector<bool> shaped(runs.size(), false);
        for (size_t k = 0; k < runs.size(); ++k) {
            const Run& r = runs[k];
            const size_t from = s.size();
            if (drawsPicture(r)) {
                // A picture: drawn as one character with its shape, or (not there, a web picture) its alt text and path
                const images::Info& info = k < pictures.size() ? pictures[k] : images::Info{};
                const std::string& target = out.links[static_cast<size_t>(r.link)];
                ImageSpan span;
                span.link = r.link;
                span.source = r.source;
                span.sourceLength = r.sourceLength;
                span.start = static_cast<int>(from);
                const PictureSize size = info.state == images::Info::State::Ok
                                                 ? pictureSize(info, r, sizeOf(r, o.size), o.width, o.blockImage)
                                                 : PictureSize{};
                if (size.width > 0 && size.height > 0) {
                    s += FORMULA_CHAR;
                    span.drawn = true;
                    span.width = size.width;
                    span.height = size.height;
                    span.descent = size.descent;
                    Shape sh;
                    sh.from = from;
                    sh.shape.isImage = true;
                    sh.shape.image = info;
                    sh.shape.width = size.width;
                    sh.shape.height = size.height;
                    sh.shape.ascent = size.height - size.descent;
                    sh.width = size.width;
                    sh.ascent = size.height - size.descent;
                    sh.descent = size.descent;
                    shapes.push_back(std::move(sh));
                    shaped[k] = true;
                } else if (info.state == images::Info::State::Web) {
                    s += r.text.empty() ? target : r.text;
                    s += "\xc2\xa0";  // (no break before the button)
                    span.web = true;
                    span.buttonStart = static_cast<int>(s.size());
                    s += "\xe2\xa4\x93\xc2\xa0Load image\xc2\xa0";  // ⤓ Load image
                    span.buttonEnd = static_cast<int>(s.size());
                    decorations.push_back({static_cast<size_t>(span.buttonStart), static_cast<size_t>(span.buttonEnd), true});
                } else {
                    if (!r.text.empty()) {
                        s += r.text;
                        s += ' ';
                    }
                    const size_t pathFrom = s.size();
                    s += target.empty() ? std::string("(no path)") : target;
                    decorations.push_back({pathFrom, s.size(), false});
                }
                span.length = static_cast<int>(s.size() - from);
                pictureSpans.push_back(span);
                sources.push_back({static_cast<int>(from), static_cast<int>(s.size() - from), r.source, r.sourceLength,
                                   r.flags});
                continue;
            }
            std::shared_ptr<const math::Formula> formula;
            if ((r.flags & Math) && !mathAsSource) {
                formula = math::formula(r.text, r.flags & DisplayMath);
            }
            s += formula && formula->ok ? std::string(FORMULA_CHAR) : r.text;
            const size_t to = s.size();
            sources.push_back({static_cast<int>(from), static_cast<int>(to - from), r.source, r.sourceLength, r.flags});
            if ((r.flags & Link) && r.link >= 0) {
                if (!links.empty() && links.back().link == r.link && links.back().end == static_cast<int>(from)) {
                    links.back().end = static_cast<int>(to);  // (a link with formatting inside: several runs)
                } else {
                    links.push_back({static_cast<int>(from), static_cast<int>(to), r.link});
                }
            }
            if (!formula) {
                continue;
            }
            MathSpan m;
            m.start = static_cast<int>(from);
            m.length = static_cast<int>(to - from);
            m.tex = r.text;
            m.display = r.flags & DisplayMath;
            if (!formula->ok) {
                m.error = formula->error;
                maths.push_back(std::move(m));
                continue;
            }
            // Its size: the text's, smaller if it is wider than the box. A display formula takes a whole line
            // (Pango breaks the lines around it) and is centered in it, with some room above and below.
            Shape sh;
            sh.from = from;
            sh.shape.formula = formula;
            sh.shape.size = sizeOf(r, o.size) * MATH_SCALE;
            const double room = o.width - (r.number.empty() ? 0 : 2 * numberWidth(r.number, o.size));
            m.number = r.number;
            if (o.width > 0 && formula->width * sh.shape.size > room) {
                sh.shape.size = std::max(room, 1.0) / formula->width;
            }
            const double inkWidth = formula->width * sh.shape.size;
            const double pad = m.display ? DISPLAY_PAD * o.size : 0;
            sh.width = m.display && o.width > 0 ? o.width - 0.01 : inkWidth;
            sh.shape.dx = (sh.width - inkWidth) / 2;
            sh.ascent = formula->ascent * sh.shape.size + pad;
            sh.descent = formula->descent * sh.shape.size + pad;
            m.inkX = sh.shape.dx;
            m.inkWidth = inkWidth;
            maths.push_back(std::move(m));
            shapes.push_back(std::move(sh));
        }
        if (cached) {
            return {std::move(cached), std::move(links), std::move(sources), std::move(maths), std::move(pictureSpans),
                    true};
        }
        xoj::util::GObjectSPtr<PangoLayout> l(pango_layout_new(context()), xoj::util::adopt);
        PangoFontDescription* d = pango_font_description_new();
        pango_font_description_set_family(d, (o.mono ? st.monoFamily : st.family).c_str());
        pango_font_description_set_absolute_size(d, o.size * PANGO_SCALE);
        if (o.bold) {
            pango_font_description_set_weight(d, PANGO_WEIGHT_BOLD);
        }
        pango_layout_set_font_description(l.get(), d);
        pango_font_description_free(d);
        pango_layout_set_width(l.get(), o.width > 0 ? static_cast<int>(o.width * PANGO_SCALE) : -1);
        pango_layout_set_wrap(l.get(), PANGO_WRAP_WORD_CHAR);
        const bool tall = std::any_of(pictureSpans.begin(), pictureSpans.end(), [&](const ImageSpan& p) {
            return p.drawn && !o.blockImage && p.height - p.descent > 1.2 * o.size;
        });
        if (tall && o.lineSpacing > 1) {
            // (a picture with a size of its own in a line: a factor sets the lines apart by the font alone, and the
            // picture would lie over the line above it)
            PangoFontMetrics* metrics =
                    pango_context_get_metrics(context(), pango_layout_get_font_description(l.get()), nullptr);
            pango_layout_set_spacing(l.get(), static_cast<int>((o.lineSpacing - 1) * pango_font_metrics_get_height(metrics)));
            pango_font_metrics_unref(metrics);
        } else {
            pango_layout_set_line_spacing(l.get(), static_cast<float>(o.lineSpacing));
        }
        pango_layout_set_alignment(l.get(), o.align);

        PangoAttrList* attrs = pango_attr_list_new();
        for (size_t k = 0; k < runs.size(); ++k) {
            const Run& r = runs[k];
            const auto from = static_cast<size_t>(sources[k].start);
            const auto to = from + static_cast<size_t>(sources[k].length);
            const double size = sizeOf(r, o.size);
            if (size != o.size) {
                insert(attrs, pango_attr_size_new_absolute(static_cast<int>(size * PANGO_SCALE)), from, to);
            }
            if (r.flags & (Subscript | Superscript)) {
                const double rise = (r.flags & Superscript ? SUPERSCRIPT_RISE : -SUBSCRIPT_DROP) * size / SCRIPT_SCALE;
                insert(attrs, pango_attr_rise_new(static_cast<int>(rise * PANGO_SCALE)), from, to);
            }
            if (r.flags & Highlight) {
                insert(attrs,
                       pango_attr_background_new(u16(HIGHLIGHT_BACKGROUND.red), u16(HIGHLIGHT_BACKGROUND.green),
                                                 u16(HIGHLIGHT_BACKGROUND.blue)),
                       from, to);
            }
            if (r.flags & Strong) {
                insert(attrs, pango_attr_weight_new(PANGO_WEIGHT_BOLD), from, to);
            }
            if (r.flags & Emphasis) {
                insert(attrs, pango_attr_style_new(PANGO_STYLE_ITALIC), from, to);
            }
            if (r.flags & Strike) {
                insert(attrs, pango_attr_strikethrough_new(true), from, to);
            }
            if ((r.flags & (st.quietLinks ? int(Underline) : Underline | Link)) && !(r.flags & Reference) && !shaped[k]) {
                insert(attrs, pango_attr_underline_new(PANGO_UNDERLINE_SINGLE), from, to);
            }
            if ((r.flags & Link) && !st.quietLinks) {
                insert(attrs,
                       pango_attr_foreground_new(u16(LINK_COLOR.red), u16(LINK_COLOR.green), u16(LINK_COLOR.blue)),
                       from, to);
            }
            if (r.flags & BadReference) {
                insert(attrs, pango_attr_foreground_new(u16(MATH_ERROR.red), u16(MATH_ERROR.green), u16(MATH_ERROR.blue)),
                       from, to);
            }
            if (r.flags & Code) {
                insert(attrs, pango_attr_family_new(st.monoFamily.c_str()), from, to);
                insert(attrs, pango_attr_size_new_absolute(static_cast<int>(size * 0.9 * PANGO_SCALE)), from, to);
                insert(attrs,
                       pango_attr_background_new(u16(INLINE_CODE_BACKGROUND.red), u16(INLINE_CODE_BACKGROUND.green),
                                                 u16(INLINE_CODE_BACKGROUND.blue)),
                       from, to);
            }
            if (r.flags & (Image | Html)) {
                insert(attrs, pango_attr_foreground_new(u16(MUTED.red), u16(MUTED.green), u16(MUTED.blue)), from, to);
            }
            if (r.flags & Image) {
                insert(attrs, pango_attr_style_new(PANGO_STYLE_ITALIC), from, to);
            }
            if ((r.flags & Math) && s.compare(from, to - from, FORMULA_CHAR) != 0) {
                // A formula's source: while it is written (the block with the cursor), or one that cannot be laid
                // out (in red)
                insert(attrs, pango_attr_family_new(st.monoFamily.c_str()), from, to);
                insert(attrs, pango_attr_size_new_absolute(static_cast<int>(size * 0.9 * PANGO_SCALE)), from, to);
                if (!mathAsSource) {
                    insert(attrs,
                           pango_attr_foreground_new(u16(MATH_ERROR.red), u16(MATH_ERROR.green), u16(MATH_ERROR.blue)),
                           from, to);
                }
            }
            if (r.color >= 0) {
                const Color c(static_cast<uint32_t>(r.color));
                insert(attrs, pango_attr_foreground_new(u16(c.red), u16(c.green), u16(c.blue)), from, to);
            }
            if (r.flags & Marker) {
                insert(attrs, pango_attr_foreground_new(u16(MARKER.red), u16(MARKER.green), u16(MARKER.blue)), from,
                       to);
            }
        }
        for (const Decoration& d: decorations) {  // pictures not drawn: the path in red, the "Load image" button
            const Color fg = d.button ? LINK_COLOR : IMAGE_ERROR;
            const Color bg = d.button ? BUTTON_BACKGROUND : IMAGE_ERROR_BACKGROUND;
            insert(attrs, pango_attr_foreground_new(u16(fg.red), u16(fg.green), u16(fg.blue)), d.from, d.to);
            insert(attrs, pango_attr_background_new(u16(bg.red), u16(bg.green), u16(bg.blue)), d.from, d.to);
            insert(attrs, pango_attr_style_new(PANGO_STYLE_NORMAL), d.from, d.to);
            if (d.button) {
                insert(attrs, pango_attr_size_new_absolute(static_cast<int>(o.size * 0.85 * PANGO_SCALE)), d.from, d.to);
            }
        }
        for (const Shape& sh: shapes) {  // the formulas and pictures drawn
            constexpr double S = PANGO_SCALE;
            PangoRectangle logical{0, static_cast<int>(-sh.ascent * S), static_cast<int>(sh.width * S),
                                   static_cast<int>((sh.ascent + sh.descent) * S)};
            PangoAttribute* a = pango_attr_shape_new_with_data(
                    &logical, &logical, new FormulaShape(sh.shape),
                    [](gconstpointer p) -> gpointer { return new FormulaShape(*static_cast<const FormulaShape*>(p)); },
                    [](gpointer p) { delete static_cast<FormulaShape*>(p); });
            insert(attrs, a, sh.from, sh.from + FORMULA_CHAR.size());
        }
        for (const CodeSpan& c: code) {  // syntax highlighting
            const auto from = static_cast<size_t>(c.start);
            const auto to = static_cast<size_t>(c.start + c.length);
            insert(attrs, pango_attr_foreground_new(u16(c.color.red), u16(c.color.green), u16(c.color.blue)), from, to);
            if (c.bold) {
                insert(attrs, pango_attr_weight_new(PANGO_WEIGHT_BOLD), from, to);
            }
            if (c.italic) {
                insert(attrs, pango_attr_style_new(PANGO_STYLE_ITALIC), from, to);
            }
        }
        pango_layout_set_text(l.get(), s.c_str(), static_cast<int>(s.size()));
        pango_layout_set_attributes(l.get(), attrs);
        pango_attr_list_unref(attrs);
        return {std::move(l), std::move(links), std::move(sources), std::move(maths), std::move(pictureSpans)};
    }

    /// The room the number of a formula takes at the end of its line (its size, and as much space before it).
    double numberWidth(const std::string& number, double size) {
        return pangoWidth(text({Run{number}}, {size}).get()) + size;
    }

    /// The numbers of the formulas in a text item, at the right end of their lines.
    void formulaNumbers(size_t index, double x, double w, const Ctx& c) {
        for (size_t k = 0; k < out.items[index].maths.size(); ++k) {
            const Item& it = out.items[index];
            const MathSpan m = it.maths[k];
            if (m.number.empty()) {
                continue;
            }
            double base = 0;
            PangoLayoutIter* iter = pango_layout_get_iter(it.layout.get());
            do {
                const PangoLayoutLine* line = pango_layout_iter_get_line_readonly(iter);
                base = it.y + pango_layout_iter_get_baseline(iter) / static_cast<double>(PANGO_SCALE);
                if (m.start < line->start_index + line->length) {
                    break;
                }
            } while (pango_layout_iter_next_line(iter));
            pango_layout_iter_free(iter);
            auto l = text({Run{m.number}}, {st.size});
            const double nx = x + w - pangoWidth(l.get());
            const double ny = base - baseline(l.get());
            addText(std::move(l), nx, ny, c.color);
        }
    }

    /// Returns its index.
    size_t addText(Laid l, double x, double atY, Color color) {
        Item it;
        it.kind = Item::Kind::Text;
        it.x = x;
        it.y = atY;
        it.width = pangoRight(l.get());
        it.height = pangoHeight(l.get());
        it.layout = std::move(l.layout);
        it.links = std::move(l.links);
        it.sources = std::move(l.sources);
        it.maths = std::move(l.maths);
        it.images = std::move(l.images);
        it.color = color;
        it.block = top;
        out.items.push_back(std::move(it));
        return out.items.size() - 1;
    }
    void addFill(double x, double atY, double w, double h, Color color) {
        Item it;
        it.kind = Item::Kind::Fill;
        it.x = x;
        it.y = atY;
        it.width = w;
        it.height = h;
        it.color = color;
        it.block = top;
        out.items.push_back(std::move(it));
    }
    void addLine(double x, double atY, double dx, double dy, Color color, double lineWidth) {
        Item it;
        it.kind = Item::Kind::Line;
        it.x = x;
        it.y = atY;
        it.width = dx;
        it.height = dy;
        it.color = color;
        it.lineWidth = lineWidth;
        it.block = top;
        out.items.push_back(std::move(it));
    }

    // --- blocks -------------------------------------------------------------------------------------------------
    void block(const Block& b, double x, double w, const Ctx& c) {
        switch (b.kind) {
            case BlockKind::Paragraph:
                paragraph(b, x, w, c);
                break;
            case BlockKind::Heading:
                heading(b, x, w, c);
                break;
            case BlockKind::CodeBlock:
                code(b, x, w);
                break;
            case BlockKind::Quote:
                quote(b, x, w, c);
                break;
            case BlockKind::BulletList:
            case BlockKind::OrderedList:
                list(b, x, w, c);
                break;
            case BlockKind::Rule:
                margin(st.size);
                open();
                addLine(x, y + 0.5, w, 0, RULE_COLOR, 1);
                y += 1;
                margin(st.size);
                break;
            case BlockKind::Html:
                html(b, x, w, c);
                break;
            case BlockKind::Table:
                table(b, x, w, c);
                break;
            case BlockKind::Caption:
                caption(b, x, w, c);
                break;
            case BlockKind::Summary:
                summary(b, x, w, c);
                break;
            case BlockKind::FrontMatter:
                break;  // (not shown; as its source while the cursor is in it)
            case BlockKind::Footnotes:
                footnotes(b, x, w, c);
                break;
            default:
                for (const Block& child: b.children) {
                    block(child, x, w, c);
                }
        }
    }

    /// What is numbered, with its number before it (made up: no place of the source).
    static std::vector<Run> numbered(const Block& b, const std::string& separator) {
        if (b.number.empty()) {
            return b.runs;
        }
        std::vector<Run> runs{Run{b.number + (b.runs.empty() ? "" : separator)}};
        runs.insert(runs.end(), b.runs.begin(), b.runs.end());
        return runs;
    }

    /// The texts of footnotes: small, below a short line.
    void footnotes(const Block& b, double x, double w, const Ctx& c) {
        margin(st.size);
        open();
        addLine(x, y + 0.5, std::min(w, 10 * st.size), 0, RULE_COLOR, 0.75);
        y += 1;
        margin(0.4 * st.size);
        for (const Block& note: b.children) {
            open();
            const double from = y;
            auto l = text(note.runs, {st.size * FOOTNOTE_SCALE, false, false, w});
            y += pangoHeight(l.get());
            addText(std::move(l), x, from, c.color);
            if (nesting == 0) {
                current.parts.push_back({from, y});
            }
            margin(0.2 * st.size);
        }
        margin(0.75 * st.size);
    }

    void paragraph(const Block& b, double x, double w, const Ctx& c) {
        margin(c.tight ? 0 : 0.75 * st.size);
        open();
        const bool block = isImageOnly(b.runs);  // (a picture alone: as wide as the column, no line spacing)
        const bool centered = block && (inFigure || b.inFigure);
        auto l = text(b.runs, {st.size, false, false, w, block ? 0.0 : LINE_SPACING,
                               centered ? PANGO_ALIGN_CENTER : PANGO_ALIGN_LEFT, block});
        const double h = pangoHeight(l.get());
        const size_t index = addText(std::move(l), x, y, c.color);
        mainItem(index);
        formulaNumbers(index, x, w, c);
        y += h;
        margin(c.tight ? 0.15 * st.size : 0.75 * st.size);
        // (a figure's caption; of a picture that is not there its alt text is shown already)
        const std::vector<ImageSpan>& pictures = out.items[index].images;
        const bool drawn = std::any_of(pictures.begin(), pictures.end(), [](const ImageSpan& i) { return i.drawn; });
        for (const Block& child: b.children) {
            if (drawn || !child.number.empty()) {
                caption(child, x, w, c);
            }
        }
    }

    /// The caption of a figure: centered below (or above) its picture; a table's: at its left.
    void caption(const Block& b, double x, double w, const Ctx& c) {
        if (b.runs.empty() && b.number.empty()) {
            return;
        }
        margin(0.4 * st.size);
        open();
        auto l = text(numbered(b, ": "), {st.size * CAPTION_SCALE, false, false, w, LINE_SPACING,
                               inFigure || b.inFigure ? PANGO_ALIGN_CENTER : PANGO_ALIGN_LEFT});
        const double h = pangoHeight(l.get());
        addText(std::move(l), x, y, c.color);
        y += h;
        margin(0.75 * st.size);
    }

    /// The <summary> of <details>: bold, with the mark of something open. A page cannot fold, so what is in the
    /// <details> is always shown below it.
    void summary(const Block& b, double x, double w, const Ctx& c) {
        if (!b.callout.empty()) {  // (the title of a callout, in its colour)
            open();
            auto l = text(b.runs, {st.size, true, false, w});
            const double h = pangoHeight(l.get());
            addText(std::move(l), x, y, Color(obsidian::calloutColor(b.callout)));
            y += h;
            margin(0.3 * st.size);
            return;
        }
        margin(0.75 * st.size);
        open();
        auto mark = text({Run{"\xe2\x96\xbe"}}, {st.size});  // ▾
        const double gutter = pangoWidth(mark.get()) + 0.35 * st.size;
        auto l = text(b.runs, {st.size, true, false, w - gutter});
        const double h = pangoHeight(l.get());
        addText(std::move(mark), x, y + baseline(l.get()) - baseline(mark.get()), MUTED);
        addText(std::move(l), x + gutter, y, c.color);
        y += h;
        margin(0.45 * st.size);
    }

    void heading(const Block& b, double x, double w, const Ctx& c) {
        const double s = st.size * headingScale(b.level);
        margin(s * (b.level <= 2 ? 1.0 : 0.8));
        open();
        auto l = text(numbered(b, "\xe2\x80\x82"), {s, true, false, w, 1.15});  // (an en space)
        const double h = pangoHeight(l.get());
        mainItem(addText(std::move(l), x, y, c.color));
        y += h;
        if (b.level <= 2) {
            y += 0.25 * s;
            addLine(x, y, w, 0, RULE_COLOR, 0.75);
            y += 0.75;
        }
        margin(s * 0.45);
    }

    void code(const Block& b, double x, double w) {
        margin(0.75 * st.size);
        open();
        std::vector<Run> runs;
        for (const Run& r: b.runs) {
            Run plain = r;
            plain.flags = 0;
            runs.push_back(std::move(plain));
        }
        while (!runs.empty() && !runs.back().text.empty() && runs.back().text.back() == '\n') {
            runs.back().text.pop_back();
            if (runs.back().text.empty()) {
                runs.pop_back();
            }
        }
        const double pad = 0.6 * st.size;
        std::string source;
        for (const Run& r: runs) {
            source += r.text;
        }
        auto l = text(runs, {st.size * 0.88, false, true, w - 2 * pad, CODE_LINE_SPACING},
                      highlight(source, b.language.empty() ? b.info : b.language));
        const double h = pangoHeight(l.get());
        addFill(x, y, w, h + 2 * pad, CODE_BACKGROUND);
        mainItem(addText(std::move(l), x + pad, y + pad, st.color));
        y += h + 2 * pad;
        margin(0.75 * st.size);
    }

    void quote(const Block& b, double x, double w, const Ctx& c) {
        margin(0.75 * st.size);
        open();
        atTop = true;
        const double start = y;
        Ctx inner = c;
        inner.tight = false;
        const double indent = 1.1 * st.size;
        if (!b.callout.empty()) {
            callout(b, x, w, inner, indent, start);
            return;
        }
        inner.color = MUTED;
        ++nesting;
        for (const Block& child: b.children) {
            block(child, x + indent, w - indent, inner);
        }
        --nesting;
        atTop = false;
        addLine(x + 0.3 * st.size, start, 0, y - start, RULE_COLOR, 2.5);
        margin(0.75 * st.size);
    }

    /// A callout ("> [!warning]"): a quote in the colour of its type, its text as the text around it. Always open.
    void callout(const Block& b, double x, double w, const Ctx& inner, double indent, double start) {
        const Color color(obsidian::calloutColor(b.callout));
        const double pad = 0.5 * st.size;
        const size_t fill = out.items.size();
        addFill(x + 0.3 * st.size, start, w - 0.3 * st.size, 0, tinted(color));
        y += pad;
        ++nesting;
        for (const Block& child: b.children) {
            block(child, x + indent, w - indent - pad, inner);
        }
        --nesting;
        atTop = false;
        y += pad;
        out.items[fill].height = y - start;
        addLine(x + 0.3 * st.size, start, 0, y - start, color, 2.5);
        margin(0.75 * st.size);
    }
    /// A very light shade of a colour.
    static Color tinted(Color c) {
        const auto light = [](uint8_t v) { return static_cast<uint8_t>(255 - (255 - v) / 12); };
        return Color(light(c.red), light(c.green), light(c.blue));
    }

    /// A check box (vector, not a font's glyph: some fonts have colored emoji for ☐ ☑).
    void checkbox(double x, double atY, double size, bool checked) {
        if (checked) {
            addFill(x, atY, size, size, LINK_COLOR);
            const Color white(0xff, 0xff, 0xff);
            addLine(x + 0.2 * size, atY + 0.52 * size, 0.22 * size, 0.22 * size, white, 0.13 * size);
            addLine(x + 0.42 * size, atY + 0.74 * size, 0.38 * size, -0.46 * size, white, 0.13 * size);
        } else {
            const double w = 0.08 * size;
            addLine(x, atY, size, 0, MUTED, w);
            addLine(x + size, atY, 0, size, MUTED, w);
            addLine(x + size, atY + size, -size, 0, MUTED, w);
            addLine(x, atY + size, 0, -size, MUTED, w);
        }
    }

    std::string bullet(int depth) const {
        static const char* bullets[] = {"\xe2\x80\xa2", "\xe2\x97\xa6", "\xe2\x96\xaa"};  // • ◦ ▪
        return bullets[depth % 3];
    }

    void list(const Block& b, double x, double w, const Ctx& c) {
        const bool ordered = b.kind == BlockKind::OrderedList;
        margin(c.tight ? 0.15 * st.size : 0.75 * st.size);
        open();
        atTop = true;
        Ctx inner = c;
        inner.tight = b.tight;
        inner.depth = c.depth + 1;

        double gutter = 1.4 * st.size;
        if (ordered) {
            const std::string widest = std::to_string(b.start + b.children.size()) + b.mark;
            auto l = text({Run{widest}}, {st.size});
            gutter = std::max(gutter, pangoWidth(l.get()) + 0.5 * st.size);
        }
        unsigned n = ordered && nesting == 0 && continuedListStart > 0 && top == 1 ? continuedListStart : b.start;
        const bool parts = nesting == 0;
        ++nesting;
        for (const Block& item: b.children) {
            const size_t first = out.items.size();
            const double itemTop = y;
            for (const Block& child: item.children) {
                block(child, x + gutter, w - gutter, inner);
            }
            if (item.children.empty()) {  // "-" alone: an empty item
                margin(b.tight ? 0.15 * st.size : 0.75 * st.size);
                open();
                y += st.size * LINE_SPACING;
            }
            // On the baseline of the item's first line
            const Item* firstText = nullptr;
            for (size_t k = first; k < out.items.size(); ++k) {
                if (out.items[k].kind == Item::Kind::Text) {
                    firstText = &out.items[k];
                    break;
                }
            }
            const double base = firstText ? firstText->y + baseline(firstText->layout.get()) : y - 0.25 * st.size;
            const double right = x + gutter - 0.45 * st.size;  // markers end here
            if (item.task) {
                const double size = 0.8 * st.size;
                checkbox(right - size, base + 0.1 * st.size - size, size, item.checked);
                out.checkBoxes.push_back({right - size, base + 0.1 * st.size - size, size, item.taskMark, item.checked});
            } else {
                const std::string marker = ordered ? std::to_string(n) + b.mark : bullet(c.depth);
                auto l = text({Run{marker}}, {st.size});
                const double mw = pangoWidth(l.get());
                const double my = base - baseline(l.get());
                out.items[addText(std::move(l), right - mw, my, c.color)].marker = true;
            }
            ++n;
            if (parts) {
                Layout::Extent e{y, itemTop};
                for (size_t k = first; k < out.items.size(); ++k) {
                    e.top = std::min(e.top, out.items[k].y);
                    e.bottom = std::max(e.bottom, out.items[k].y + std::max(out.items[k].height, 0.0));
                }
                current.parts.push_back(e);
            }
        }
        --nesting;
        atTop = false;
        margin(c.tight ? 0.15 * st.size : 0.75 * st.size);
    }

    void html(const Block& b, double x, double w, const Ctx& c) {
        if (b.known) {  // (<figure>, <details>: the blocks in it)
            for (const Block& child: b.children) {
                block(child, x, w, c);
            }
            inFigure = b.figure > 0 || (b.figure == 0 && inFigure);
            return;
        }
        std::string s = plainText(b);
        const auto first = s.find_first_not_of(" \t\r\n");
        const auto last = s.find_last_not_of(" \t\r\n");
        if (first == std::string::npos) {
            return;
        }
        s = s.substr(first, last - first + 1);
        if (s.rfind("<!--", 0) == 0 && s.size() >= 7 && s.compare(s.size() - 3, 3, "-->") == 0) {
            return;  // a comment: not shown (also the page markers of the boxes)
        }
        if (text::pageBreak(s)) {
            return;  // a page break: the page ends there (MdPaginate), nothing is drawn
        }
        margin(0.75 * st.size);
        open();
        Run r{s};
        r.flags = Html;
        auto l = text({r}, {st.size * 0.88, false, true, w, CODE_LINE_SPACING});
        const double h = pangoHeight(l.get());
        addText(std::move(l), x, y, st.color);
        y += h;
        margin(0.75 * st.size);
    }

    /// A row of a table (the header first).
    struct TableRow {
        const Block* block;
        bool header;
    };

    /// Per column of a table, padding included: its widest character, its widest word (min-content) and its longest
    /// line (max-content), for its text at a size.
    struct ColumnWidths {
        std::vector<double> chars, words, lines;
        static double sum(const std::vector<double>& v) {
            double s = 0;
            for (double x: v) {
                s += x;
            }
            return s;
        }
    };
    ColumnWidths measureColumns(const std::vector<TableRow>& rows, size_t columns, double size) {
        const double pad = 0.4 * size;
        ColumnWidths m{std::vector<double>(columns, 2 * pad + 1), std::vector<double>(columns, 2 * pad + 1),
                       std::vector<double>(columns, 2 * size)};
        for (const TableRow& r: rows) {
            for (size_t i = 0; i < r.block->children.size() && i < columns; ++i) {
                const std::vector<Run>& runs = r.block->children[i].runs;
                if (runs.empty()) {
                    continue;
                }
                auto l = text(runs, {size, r.header});
                m.chars[i] = std::max(m.chars[i], widestPiece(l.get(), true) + 2 * pad + 1);
                m.words[i] = std::max(m.words[i], widestPiece(l.get(), false) + 2 * pad + 1);
                m.lines[i] = std::max(m.lines[i], pangoWidth(l.get()) + 2 * pad + 1);
            }
        }
        for (size_t i = 0; i < columns; ++i) {
            m.words[i] = std::max(m.words[i], m.chars[i]);
            m.lines[i] = std::max(m.lines[i], m.words[i]);
        }
        return m;
    }

    /// A table's columns share the width as in a browser's automatic table layout (CSS 2.1 §17.5.2.2, the HTML
    /// table algorithm, as VS Code's preview and GitHub lay out a table): every column its longest line if they all
    /// fit; else every column its widest word, and the rest of the width in proportion to how much more its longest
    /// line needs. Words are only broken when even they do not fit at the smallest size a table is drawn at
    /// (MIN_TABLE_SCALE); then every column gets its widest character at least, so no cell runs over the next.
    static std::vector<double> columnWidths(const ColumnWidths& m, double w) {
        const auto between = [w](const std::vector<double>& lo, const std::vector<double>& hi) {
            const double sumLo = ColumnWidths::sum(lo);
            const double sumHi = ColumnWidths::sum(hi);
            const double f = sumHi > sumLo ? std::clamp((w - sumLo) / (sumHi - sumLo), 0.0, 1.0) : 0.0;
            std::vector<double> out(lo.size());
            for (size_t i = 0; i < lo.size(); ++i) {
                out[i] = lo[i] + f * (hi[i] - lo[i]);
            }
            return out;
        };
        if (ColumnWidths::sum(m.lines) <= w) {
            return m.lines;
        }
        if (ColumnWidths::sum(m.words) <= w) {
            return between(m.words, m.lines);
        }
        if (ColumnWidths::sum(m.chars) <= w) {
            return between(m.chars, m.words);
        }
        std::vector<double> out = m.chars;  // (not even the characters fit: in proportion to them)
        const double f = w / ColumnWidths::sum(m.chars);
        for (double& x: out) {
            x *= f;
        }
        return out;
    }

    /// The smallest a table is drawn (of the text's size) to keep its words whole when they do not fit side by side:
    /// a table wider than the box is drawn smaller instead (a page does not scroll), down to this; below it, words
    /// break, and only when not even single characters fit is it drawn smaller still.
    static constexpr double MIN_TABLE_SCALE = 0.6;

    void table(const Block& b, double x, double w, const Ctx& c) {
        std::vector<TableRow> rows;
        for (const Block& part: b.children) {
            for (const Block& row: part.children) {
                rows.push_back({&row, part.kind == BlockKind::TableHead});
            }
        }
        size_t columns = 0;
        for (const TableRow& r: rows) {
            columns = std::max(columns, r.block->children.size());
        }
        if (columns == 0) {
            return;
        }
        margin(0.75 * st.size);
        open();
        // The size of its text: the body's, smaller when its words (or, past MIN_TABLE_SCALE, its characters) do not
        // fit side by side. Measured again at the smaller size (a formula or a picture does not shrink in proportion
        // to the text), a few times at most.
        double size = st.size;
        ColumnWidths m = measureColumns(rows, columns, size);
        for (int k = 0; k < 4; ++k) {
            const double words = ColumnWidths::sum(m.words);
            const double chars = ColumnWidths::sum(m.chars);
            double next = size;
            if (words > w + 0.01 && size > st.size * MIN_TABLE_SCALE + 0.001) {
                next = std::max(st.size * MIN_TABLE_SCALE, size * w / words);
            } else if (words > w + 0.01 && chars > w + 0.01) {
                next = size * w / chars;
            }
            if (next >= size - 0.001) {
                break;
            }
            size = next;
            m = measureColumns(rows, columns, size);
        }
        const std::vector<double> widths = columnWidths(m, w);
        const double total = ColumnWidths::sum(widths);
        const double pad = 0.4 * size;
        const double start = y;
        for (const TableRow& r: rows) {
            std::vector<Laid> cells;
            double h = 0;
            for (size_t i = 0; i < columns; ++i) {
                static const std::vector<Run> none;
                const Block* cell = i < r.block->children.size() ? &r.block->children[i] : nullptr;
                PangoAlignment align = PANGO_ALIGN_LEFT;
                if (cell && cell->align == Align::Center) {
                    align = PANGO_ALIGN_CENTER;
                } else if (cell && cell->align == Align::Right) {
                    align = PANGO_ALIGN_RIGHT;
                }
                cells.push_back(text(cell ? cell->runs : none,
                                     {size, r.header, false, std::max(widths[i] - 2 * pad, 0.01), LINE_SPACING, align}));
                h = std::max(h, pangoHeight(cells.back().get()));
            }
            if (r.header) {
                addFill(x, y, total, h + 2 * pad, TABLE_HEADER_BACKGROUND);
            }
            double cx = x;
            for (size_t i = 0; i < columns; ++i) {
                addText(std::move(cells[i]), cx + pad, y + pad, c.color);
                cx += widths[i];
            }
            addLine(x, y, total, 0, RULE_COLOR, 0.75);
            if (nesting == 0) {
                current.parts.push_back({y, y + h + 2 * pad});
            }
            y += h + 2 * pad;
        }
        addLine(x, y, total, 0, RULE_COLOR, 0.75);
        double cx = x;
        for (size_t i = 0; i <= columns; ++i) {
            addLine(cx, start, 0, y - start, RULE_COLOR, 0.75);
            if (i < columns) {
                cx += widths[i];
            }
        }
        margin(0.75 * st.size);
    }

    void mainItem(size_t index) {
        if (nesting == 0) {
            current.item = static_cast<int>(index);
        }
    }

    /// A page's slice that continues a numbered list: "<!-- xqt:cont list start=4 -->" (see MdPaginate).
    static unsigned continuationStart(const Document& doc) {
        if (doc.root.children.empty() || doc.root.children[0].kind != BlockKind::Html) {
            return 0;
        }
        const std::string s = plainText(doc.root.children[0]);
        const auto at = s.find("start=");
        if (s.rfind("<!-- xqt:cont", 0) != 0 || at == std::string::npos) {
            return 0;
        }
        return static_cast<unsigned>(std::strtoul(s.c_str() + at + 6, nullptr, 10));
    }

    /// The block with the cursor, as its source: the text of its runs keeps its formatting, the marks between them
    /// are dimmed. Its item's text is exactly source[begin, end) (without a last line break, unless the cursor is
    /// after it), so a place in it is a place in the source.
    void rawBlock(const Block* b, size_t begin, size_t end, const Ctx& c) {
        using namespace text;
        std::string raw(source.substr(begin, end - begin));
        if (!raw.empty() && raw.back() == '\n' && active < end) {
            raw.pop_back();
        }
        const size_t rawEnd = begin + raw.size();
        std::vector<const Run*> content;
        if (b) {
            collectRuns(*b, begin, rawEnd, content);
        }
        std::sort(content.begin(), content.end(), [](const Run* a, const Run* z) { return a->source < z->source; });
        std::vector<Run> runs;
        size_t pos = begin;
        const auto marks = [&](size_t to) {
            if (to > pos) {
                Run m;
                m.text = raw.substr(pos - begin, to - pos);
                m.flags = Marker;
                m.source = pos;
                m.sourceLength = to - pos;
                runs.push_back(std::move(m));
                pos = to;
            }
        };
        for (const Run* r: content) {
            if (r->source < pos) {
                continue;
            }
            marks(r->source);
            runs.push_back(*r);
            pos = r->source + r->sourceLength;
        }
        marks(rawEnd);
        if (runs.empty()) {
            Run empty;
            empty.source = begin;
            runs.push_back(empty);
        }

        const BlockKind kind = b ? b->kind : BlockKind::Paragraph;
        TextOptions o{st.size, false, false, st.width};
        std::vector<CodeSpan> code;
        double pad = 0;
        if (kind == BlockKind::Heading) {
            o = {st.size * headingScale(b->level), true, false, st.width, 1.15};
        } else if (kind == BlockKind::CodeBlock || kind == BlockKind::Table || kind == BlockKind::Html ||
                   kind == BlockKind::FrontMatter) {
            pad = kind == BlockKind::CodeBlock ? 0.6 * st.size : 0;
            o = {st.size * 0.88, false, true, st.width - 2 * pad, CODE_LINE_SPACING};
            if (kind == BlockKind::CodeBlock && b->fenced) {
                // Highlighted as when drawn: the lines between the fences
                const size_t from = nextLine(source, begin);
                const std::string fence = fenceOf(lineAt(source, begin));
                size_t to = from;
                while (to < rawEnd && !closesFence(lineAt(source, to), fence)) {
                    to = nextLine(source, to);
                }
                to = std::min(to, rawEnd);
                if (from < to) {
                    for (CodeSpan s: highlight(std::string(source.substr(from, to - from)),
                                               b->language.empty() ? b->info : b->language)) {
                        s.start += static_cast<int>(from - begin);
                        code.push_back(s);
                    }
                }
            }
        }
        margin(kind == BlockKind::Heading ? o.size * 0.8 : 0.75 * st.size);
        open();
        mathAsSource = true;  // (its formulas as their source: they are being written)
        auto l = text(runs, o, code);
        mathAsSource = false;
        const double h = pangoHeight(l.get());
        size_t index = 0;
        if (pad > 0) {
            addFill(0, y, st.width, h + 2 * pad, CODE_BACKGROUND);
            index = addText(std::move(l), pad, y + pad, c.color);
        } else {
            index = addText(std::move(l), 0, y, c.color);
        }
        y += h + 2 * pad;
        if (b) {
            mainItem(index);
        }
        out.rawItem = static_cast<int>(index);
        out.rawBegin = begin;
        out.rawEnd = rawEnd;
        if (b && kind == BlockKind::Paragraph) {
            displayPreview(*b, c);
        }
        if (b) {
            picturePreview(*b, c);
        }
        margin(kind == BlockKind::Heading ? o.size * 0.45 : 0.75 * st.size);
    }

    /// Below a paragraph being written that has $$…$$ formulas: how they look (as Obsidian shows a formula block
    /// being written). Only drawn: no place of the source is in it.
    void displayPreview(const Block& b, const Ctx& c) {
        for (const Run& r: mergedFormulas(b.runs)) {
            if (!(r.flags & DisplayMath)) {
                continue;
            }
            Run shown = r;
            shown.flags = Math | DisplayMath;
            auto l = text({shown}, {st.size, false, false, st.width});
            l.sources.clear();
            l.links.clear();
            const double h = pangoHeight(l.get());
            addText(std::move(l), 0, y, c.color);
            y += h;
        }
    }

    /// Below a block being written that has pictures: the pictures (as the formula preview), each on a line of its
    /// own, as big as they are drawn when the block is not written (a block image as wide as the column). Only
    /// drawn: no place of the source is in it (a web picture's "Load image" works there too).
    void picturePreview(const Block& b, const Ctx& c) {
        const bool block = isImageOnly(b.runs);
        for (const Run& r: b.runs) {
            if (!(r.flags & Image) || r.link < 0 || static_cast<size_t>(r.link) >= out.links.size()) {
                continue;
            }
            Run shown = r;
            shown.flags = Image;
            auto l = text({shown}, {st.size, false, false, st.width, block ? 0.0 : LINE_SPACING, PANGO_ALIGN_LEFT, block});
            l.sources.clear();
            l.links.clear();
            const double h = pangoHeight(l.get());
            addText(std::move(l), 0, y, c.color);
            y += h;
        }
        for (const Block& child: b.children) {
            picturePreview(child, c);
        }
    }

    /// Whether the cursor (`active`) is on the lines after a fenced code block that is closed (not on its lines).
    bool afterClosedCode(const Block& b) const {
        using namespace text;
        if (b.kind != BlockKind::CodeBlock || !b.fenced || active < rawSpan.end || rawSpan.end == 0) {
            return false;
        }
        const std::string fence = fenceOf(lineAt(source, rawSpan.begin));
        const size_t last = lineStart(source, rawSpan.end - 1);  // (its last line)
        return !fence.empty() && last > rawSpan.begin && closesFence(lineAt(source, last), fence);
    }

    static void collectRuns(const Block& b, size_t from, size_t to, std::vector<const Run*>& out) {
        for (const Run& r: b.runs) {
            // (only text that is the source as it is: not made-up breaks, not entities)
            if (r.source != NO_SOURCE && r.sourceLength == r.text.size() && r.source >= from &&
                r.source + r.sourceLength <= to && r.sourceLength > 0) {
                out.push_back(&r);
            }
        }
        for (const Block& child: b.children) {
            collectRuns(child, from, to, out);
        }
    }

    const Style& st;
    std::string_view source;
    size_t active;
    bool mathAsSource = false;  ///< formulas as their source (the block being written)
    bool shortcodes = true;     ///< ":smile:" shown as 😄 (not in a plain text)
    BlockSpan rawSpan;
    Layout out;
    Layout::Extent current;  ///< item and parts of the top-level block being laid out
    int nesting = 0;         ///< in a list or quote
    bool inFigure = false;   ///< between a <figure> and its </figure> (blank lines are between them)
    unsigned continuedListStart = 0;
    size_t top = 0;
    double y = 0;
    double pending = 0;
    bool atTop = true;
};

}  // namespace

double headingScale(int level) {
    static const double scales[] = {2.0, 1.5, 1.25, 1.1, 1.0, 0.9};
    return scales[std::clamp(level, 1, 6) - 1];
}

Layout layout(const Document& doc, const Style& style, std::string_view source, size_t active) {
    return Layouter(style, source, active).run(doc);
}

std::optional<LinkHit> linkAt(const Layout& layout, double x, double y) {
    for (const Item& it: layout.items) {
        if (it.kind != Item::Kind::Text || it.links.empty() || x < it.x || y < it.y || x > it.x + it.width ||
            y > it.y + it.height) {
            continue;
        }
        int index = 0;
        int trailing = 0;
        if (!pango_layout_xy_to_index(it.layout.get(), static_cast<int>((x - it.x) * PANGO_SCALE),
                                      static_cast<int>((y - it.y) * PANGO_SCALE), &index, &trailing)) {
            continue;  // (beside the text of the line)
        }
        for (const LinkSpan& span: it.links) {
            if (index >= span.start && index < span.end && span.link < static_cast<int>(layout.links.size())) {
                PangoRectangle a;
                PangoRectangle b;
                pango_layout_index_to_pos(it.layout.get(), span.start, &a);
                pango_layout_index_to_pos(it.layout.get(), std::max(span.start, span.end - 1), &b);
                if (a.y != b.y) {  // (over several lines: the part on the tapped line)
                    pango_layout_index_to_pos(it.layout.get(), index, &a);
                    b = a;
                }
                LinkHit hit;
                hit.target = layout.links[static_cast<size_t>(span.link)];
                hit.wiki = static_cast<size_t>(span.link) < layout.wikiLinks.size() &&
                           layout.wikiLinks[static_cast<size_t>(span.link)];
                hit.x = it.x + a.x / static_cast<double>(PANGO_SCALE);
                hit.y = it.y + a.y / static_cast<double>(PANGO_SCALE);
                hit.width = (b.x + b.width - a.x) / static_cast<double>(PANGO_SCALE);
                hit.height = a.height / static_cast<double>(PANGO_SCALE);
                return hit;
            }
        }
    }
    return std::nullopt;
}

std::vector<LinkHit> linkBoxes(const Layout& layout) {
    std::vector<LinkHit> out;
    for (const Item& it: layout.items) {
        if (it.kind != Item::Kind::Text || it.links.empty()) {
            continue;
        }
        const char* text = pango_layout_get_text(it.layout.get());
        for (const LinkSpan& span: it.links) {
            if (span.link < 0 || span.link >= static_cast<int>(layout.links.size()) || span.end <= span.start) {
                continue;
            }
            // Character by character: one box per line the link is on
            std::vector<LinkHit> lines;
            for (int i = span.start; i < span.end; i = static_cast<int>(g_utf8_next_char(text + i) - text)) {
                PangoRectangle r;
                pango_layout_index_to_pos(it.layout.get(), i, &r);
                const double x0 = it.x + std::min(r.x, r.x + r.width) / static_cast<double>(PANGO_SCALE);
                const double x1 = it.x + std::max(r.x, r.x + r.width) / static_cast<double>(PANGO_SCALE);
                const double y = it.y + r.y / static_cast<double>(PANGO_SCALE);
                const double h = r.height / static_cast<double>(PANGO_SCALE);
                if (!lines.empty() && std::abs(lines.back().y - y) < 0.01) {
                    LinkHit& l = lines.back();
                    const double right = std::max(l.x + l.width, x1);
                    l.x = std::min(l.x, x0);
                    l.width = right - l.x;
                    l.height = std::max(l.height, h);
                    continue;
                }
                LinkHit l;
                l.target = layout.links[static_cast<size_t>(span.link)];
                l.wiki = static_cast<size_t>(span.link) < layout.wikiLinks.size() &&
                         layout.wikiLinks[static_cast<size_t>(span.link)];
                l.x = x0;
                l.y = y;
                l.width = x1 - x0;
                l.height = h;
                lines.push_back(std::move(l));
            }
            out.insert(out.end(), lines.begin(), lines.end());
        }
    }
    return out;
}

std::optional<Layout::CheckBox> checkBoxAt(const Layout& layout, double x, double y) {
    for (const Layout::CheckBox& box: layout.checkBoxes) {
        const double around = box.size * 0.4;  // (a finger is not a pin)
        if (box.mark != NO_SOURCE && x >= box.x - around && x <= box.x + box.size + around && y >= box.y - around &&
            y <= box.y + box.size + around) {
            return box;
        }
    }
    return std::nullopt;
}

std::string toggledTask(const std::string& source, size_t mark) {
    std::string out = source;
    if (mark < out.size()) {
        out[mark] = out[mark] == ' ' ? 'x' : ' ';
    }
    return out;
}

std::vector<Rect> textRects(const Item& it, int from, int to) {
    std::vector<Rect> out;
    if (it.kind != Item::Kind::Text || !it.layout || from >= to) {
        return out;
    }
    constexpr double S = PANGO_SCALE;
    PangoLayout* l = it.layout.get();
    PangoLayoutIter* iter = pango_layout_get_iter(l);
    do {
        PangoLayoutLine* line = pango_layout_iter_get_line_readonly(iter);
        const int start = line->start_index;
        const int end = start + line->length;
        if (end <= from || start >= to) {
            if (start >= to) {
                break;
            }
            continue;
        }
        // Left and right: the drawn range on this line; top and height: its first character's (as a caret's)
        int* ranges = nullptr;
        int n = 0;
        pango_layout_line_get_x_ranges(line, std::max(from, start), std::min(to, end), &ranges, &n);
        if (n > 0) {
            int left = ranges[0];
            int right = ranges[1];
            for (int k = 1; k < n; ++k) {
                left = std::min(left, ranges[2 * k]);
                right = std::max(right, ranges[2 * k + 1]);
            }
            PangoRectangle first;
            pango_layout_index_to_pos(l, std::max(from, start), &first);
            Rect r{it.x + left / S, it.y + first.y / S, (right - left) / S, first.height / S};
            for (const MathSpan& m: it.maths) {
                // A display formula takes its whole line: where it is drawn in it
                if (m.display && m.error.empty() && std::max(from, start) == m.start &&
                    std::min(to, end) == m.start + m.length) {
                    r.x += m.inkX;
                    r.width = m.inkWidth;
                }
            }
            out.push_back(r);
        }
        g_free(ranges);
    } while (pango_layout_iter_next_line(iter));
    pango_layout_iter_free(iter);
    return out;
}

std::vector<Rect> sourceRects(const Layout& layout, size_t begin, size_t end) {
    std::vector<Rect> out;
    for (const Item& it: layout.items) {
        if (it.kind != Item::Kind::Text) {
            continue;
        }
        // The bytes of the item's text from that source, joined where they touch
        int from = -1;
        int to = -1;
        const auto flush = [&] {
            if (from >= 0 && to > from) {
                const auto rects = textRects(it, from, to);
                out.insert(out.end(), rects.begin(), rects.end());
            }
            from = to = -1;
        };
        for (const SourceMap& m: it.sources) {
            if (m.source == NO_SOURCE || m.length == 0 || m.source + std::max<size_t>(m.sourceLength, 1) <= begin ||
                m.source >= end) {
                continue;
            }
            int a = m.start;
            int b = m.start + m.length;
            if (m.sourceLength == static_cast<size_t>(m.length)) {  // (the text is the source: byte for byte)
                a = m.start + static_cast<int>(std::max(begin, m.source) - m.source);
                b = m.start + static_cast<int>(std::min(end, m.source + m.sourceLength) - m.source);
            }
            if (a != to) {
                flush();
                from = a;
            }
            to = b;
        }
        flush();
    }
    return out;
}

std::string searchText(const Item& it) {
    if (it.kind != Item::Kind::Text || !it.layout) {
        return {};
    }
    const std::string_view laid = pango_layout_get_text(it.layout.get());
    if (it.maths.empty()) {
        return std::string(laid);
    }
    std::string out;
    size_t at = 0;
    for (const MathSpan& m: it.maths) {
        if (!m.error.empty() || static_cast<size_t>(m.start) < at) {
            continue;  // (not drawn: its source is in the text)
        }
        out.append(laid.substr(at, static_cast<size_t>(m.start) - at));
        out += m.tex;
        at = static_cast<size_t>(m.start + m.length);
    }
    out.append(laid.substr(std::min(at, laid.size())));
    return out;
}

std::pair<int, int> layoutRange(const Item& it, int from, int to) {
    // Walk the formulas drawn: before each, the texts are the same, shifted by what the sources before added
    int shift = 0;  // (searched text - Pango text)
    int laidFrom = -1;
    int laidTo = -1;
    for (const MathSpan& m: it.maths) {
        if (!m.error.empty()) {
            continue;
        }
        const int texStart = m.start + shift;
        const int texEnd = texStart + static_cast<int>(m.tex.size());
        if (laidFrom < 0 && from < texEnd) {
            laidFrom = from < texStart ? from - shift : m.start;
        }
        if (laidTo < 0 && to <= texEnd) {
            laidTo = to <= texStart ? to - shift : m.start + m.length;
        }
        shift += static_cast<int>(m.tex.size()) - m.length;
    }
    if (laidFrom < 0) {
        laidFrom = from - shift;
    }
    if (laidTo < 0) {
        laidTo = to - shift;
    }
    return {laidFrom, std::max(laidFrom, laidTo)};
}

std::vector<Rect> findText(const Layout& layout, const std::string& search) {
    std::vector<Rect> found;
    if (search.empty()) {
        return found;
    }
    const std::string pattern = StringUtils::toLowerCase(search);
    for (const Item& it: layout.items) {
        if (it.kind != Item::Kind::Text) {
            continue;
        }
        // (the source of a formula is searched; a match in it marks the formula)
        const std::string shown = searchText(it);
        const std::string text = StringUtils::toLowerCase(shown);
        for (size_t pos = text.find(pattern); pos != std::string::npos; pos = text.find(pattern, pos + 1)) {
            // (a lower case of another length moves the places a little; they stay in the text)
            const auto from = static_cast<int>(std::min(pos, shown.size()));
            const auto to = static_cast<int>(std::min(pos + pattern.size(), shown.size()));
            const auto [a, b] = layoutRange(it, from, to);
            const auto rects = textRects(it, a, b);
            found.insert(found.end(), rects.begin(), rects.end());
        }
    }
    return found;
}

std::optional<MathHit> mathAt(const Layout& layout, double x, double y) {
    for (const Item& it: layout.items) {
        for (const MathSpan& m: it.maths) {
            for (const Rect& r: textRects(it, m.start, m.start + m.length)) {
                if (x >= r.x && x <= r.x + r.width && y >= r.y && y <= r.y + r.height) {
                    return MathHit{m, r};
                }
            }
        }
    }
    return std::nullopt;
}

std::optional<ImageButtonHit> imageButtonAt(const Layout& layout, double x, double y) {
    for (const Item& it: layout.items) {
        for (const ImageSpan& p: it.images) {
            if (!p.web || p.buttonStart < 0 || p.link < 0 || static_cast<size_t>(p.link) >= layout.links.size()) {
                continue;
            }
            for (const Rect& r: textRects(it, p.buttonStart, p.buttonEnd)) {
                const double around = 2;  // (a finger is not a pin)
                if (x >= r.x - around && x <= r.x + r.width + around && y >= r.y - around &&
                    y <= r.y + r.height + around) {
                    return ImageButtonHit{layout.links[static_cast<size_t>(p.link)], r};
                }
            }
        }
    }
    return std::nullopt;
}

std::vector<ImageHit> imageRects(const Layout& layout) {
    std::vector<ImageHit> out;
    for (const Item& it: layout.items) {
        for (const ImageSpan& p: it.images) {
            const std::string link = p.link >= 0 && static_cast<size_t>(p.link) < layout.links.size()
                                             ? layout.links[static_cast<size_t>(p.link)]
                                             : std::string();
            if (!p.drawn) {
                for (const Rect& r: textRects(it, p.start, p.start + p.length)) {
                    out.push_back({link, r, false, p.source, p.sourceLength});
                }
                continue;
            }
            // Where its character is, on its line's baseline (see pictureSize)
            int line = 0;
            pango_layout_index_to_line_x(it.layout.get(), p.start, false, &line, nullptr);
            PangoRectangle at;
            pango_layout_index_to_pos(it.layout.get(), p.start, &at);  // (also in a centered line)
            PangoLayoutIter* iter = pango_layout_get_iter(it.layout.get());
            for (int i = 0; i < line && pango_layout_iter_next_line(iter); ++i) {
            }
            const double base = pango_layout_iter_get_baseline(iter) / static_cast<double>(PANGO_SCALE);
            pango_layout_iter_free(iter);
            out.push_back({link,
                           Rect{it.x + std::min(at.x, at.x + at.width) / static_cast<double>(PANGO_SCALE),
                                it.y + base - (p.height - p.descent), p.width, p.height},
                           true, p.source, p.sourceLength});
        }
    }
    return out;
}

void draw(cairo_t* cr, const Layout& layout) {
    cairo_save(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    for (const Item& it: layout.items) {
        Util::cairo_set_source_rgbi(cr, it.color);
        switch (it.kind) {
            case Item::Kind::Fill:
                cairo_rectangle(cr, it.x, it.y, it.width, it.height);
                cairo_fill(cr);
                break;
            case Item::Kind::Line:
                cairo_set_line_width(cr, it.lineWidth);
                cairo_move_to(cr, it.x, it.y);
                cairo_line_to(cr, it.x + it.width, it.y + it.height);
                cairo_stroke(cr);
                break;
            case Item::Kind::Text:
                cairo_move_to(cr, it.x, it.y);
                emoji::showLayout(cr, it.layout.get());  // (colour emoji sharp in PDFs)
                break;
        }
    }
    // No current point left behind (the path is not part of the saved state): Pango draws the next layout at it, and
    // a text box drawn after this box would be where its last line is
    cairo_new_path(cr);
    cairo_restore(cr);
}

}  // namespace xqt::md
