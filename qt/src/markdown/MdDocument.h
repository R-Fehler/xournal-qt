/*
 * xournal-qt: a parsed Markdown text (CommonMark + GitHub extensions, parsed by md4c) as a tree of blocks with
 * formatted text runs. Every run knows where its text is in the source, so a place in the rendered text can be
 * mapped back to the source (editing), and blocks know the source range they came from (pages are split there).
 *
 * Qt-free: it is used from the page renderer, which runs in upstream's render path (worker threads, PDF export).
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <cstddef>
#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace xqt::md {

constexpr size_t NO_SOURCE = static_cast<size_t>(-1);

/// Inline formatting of a run (combined).
enum RunFlag : uint32_t {
    Strong = 1 << 0,
    Emphasis = 1 << 1,
    Strike = 1 << 2,
    Code = 1 << 3,   ///< inline code (not a code block)
    Link = 1 << 4,
    Underline = 1 << 5,
    Image = 1 << 6,  ///< alt text of an image
    Math = 1 << 7,   ///< the TeX source of a formula, $…$ or $$…$$ (without the marks; drawn by MdMath)
    Html = 1 << 8,   ///< raw inline HTML (shown as it is)
    Marker = 1 << 9, ///< Markdown marks shown while editing (the source of the block being edited)
    DisplayMath = 1 << 10,  ///< with Math: a $$…$$ formula (a centered block of its own)
    Subscript = 1 << 11,    ///< <sub> (the small set of HTML that is read: MdHtml.h)
    Superscript = 1 << 12,  ///< <sup>
    Highlight = 1 << 13,    ///< <mark>
    Styled = 1 << 14,       ///< <span style="…">: Run::color, Run::size
    Reference = 1 << 15,    ///< with Link: the number of a label or footnote ("fig. 3"), MdReferences.h
    BadReference = 1 << 16, ///< a reference to a label that is not there (its source)
};

/// The size of a run's text: `scale` times `points` (0: times the size of the text around it).
struct TextSize {
    double points = 0;
    double scale = 1;
    bool operator==(const TextSize&) const = default;
};

struct Run {
    std::string text;         ///< as shown (UTF-8): entities decoded, a soft break is a space, a hard break U+2028
    uint32_t flags = 0;
    int link = -1;            ///< index into Document::links (Link / Image)
    size_t source = NO_SOURCE;  ///< offset of the text in the source (NO_SOURCE: made up, e.g. a soft break)
    size_t sourceLength = 0;
    int32_t color = -1;       ///< 0xRRGGBB (-1: the text's; with Styled)
    TextSize size;            ///< (with Styled)
    std::string number;       ///< of a display formula with a label: "(2)" (on its last run)
    int imageWidth = 0;       ///< of a picture, as written: pixels ("![[figure.png|200x100]]"; 0: its own, in a
                              ///< line of text the line's height; -1: its own there too)
    int imageHeight = 0;
};

enum class BlockKind {
    Document,
    Paragraph,
    Heading,
    CodeBlock,
    Quote,
    BulletList,
    OrderedList,
    ListItem,
    Rule,
    Html,
    Table,
    TableHead,
    TableBody,
    TableRow,
    TableHeaderCell,
    TableCell,
    Caption,  ///< the text below a picture or beside a table: <figcaption>
    Summary,  ///< the <summary> of <details>
    FrontMatter,  ///< "---" … "---" at the start of the text (not drawn)
    Footnotes,    ///< the texts of footnotes, "[^1]: …": its children
    Footnote,
};

enum class Align { Default, Left, Center, Right };

struct Block {
    BlockKind kind = BlockKind::Document;
    int level = 0;            ///< heading 1–6
    // lists
    bool tight = true;
    char mark = 0;            ///< '-', '*', '+' (bullet) or '.', ')' (ordered)
    unsigned start = 1;       ///< first number of an ordered list
    bool task = false;        ///< a list item with [ ] / [x]
    bool checked = false;
    size_t taskMark = NO_SOURCE;  ///< the source offset of its mark (the " " or "x" between the brackets)
    // code blocks
    std::string info;         ///< the fence's info string
    std::string language;     ///< its first word
    bool fenced = false;
    // HTML blocks (MdHtml.h)
    bool known = false;       ///< made of <figure> and <details>: drawn as `children`, not as text
    int figure = 0;           ///< the blocks after it are in its <figure> (1), or no more (-1)
    bool inFigure = false;    ///< a block in an HTML block's <figure>
    // what is numbered (MdReferences.h)
    std::string number;       ///< of a heading ("1.2"), a caption ("Figure 3"), a footnote ("2"); not in the runs
    std::string label;        ///< a footnote's id
    std::string callout;      ///< a quote that is one ("> [!warning]"): its type; "embed": the card of ![[a note]]. Its
                              ///< title is its first child, a Summary with the type too (MdObsidian.h)
    // table cells
    Align align = Align::Default;

    std::vector<Run> runs;    ///< text (leaf blocks: paragraph, heading, code, html, table cell)
    std::vector<Block> children;
    /// Source range of the text of the block and everything in it (NO_SOURCE: no text, e.g. a rule). The markup
    /// before the first and after the last text (a "# ", a fence) is not included.
    size_t textBegin = NO_SOURCE;
    size_t textEnd = NO_SOURCE;
};

/// A plain text (a .txt edited as a document, qt/docs/features/md-editor.md): a source that starts with this line (a
/// Markdown comment) is no Markdown. It is laid out line by line as it is: every line of it is a paragraph of one run,
/// the text of that line, with no formatting. A page's slice that continues a plain text starts with
/// "<!-- xqt:cont plain -->" (MdPaginate.h).
constexpr std::string_view PLAIN_MARKER = "<!-- xqt:plain -->";
constexpr std::string_view PLAIN_CONTINUATION = "<!-- xqt:cont plain -->";
/// Whether a source is a plain text (it starts with one of the lines above), or a Markdown file shown as its source
/// (MdRaw.h: laid out the same way, in colours).
bool isPlain(std::string_view source);

/// What can be referred to: {#sec:intro}, {#fig:gear}, …; a heading without one by the id Pandoc makes of its words
/// (`automatic`); a footnote's text and its first use ("fn:1", "fnref:1", automatic).
struct Label {
    std::string id;
    std::string number;   ///< "1.2", "3" ("": an unnumbered heading)
    std::string text;     ///< the heading, the caption, the formula's TeX
    size_t offset = 0;    ///< in the source
    bool automatic = false;
};
/// A reference to a label ("fig:gear") or a footnote ("^1").
struct Use {
    std::string id;
    size_t offset = 0;
};
/// How many of each kind were counted so far.
struct Counters {
    std::array<int, 6> section{};
    int figure = 0;
    int equation = 0;
    int table = 0;
    bool operator==(const Counters&) const = default;
};
struct Step {
    size_t offset = 0;  ///< of what was counted
    Counters after;
};

struct Document {
    Block root;
    bool plain = false;  ///< a plain text (isPlain): its first block is the marker line, then one per line
    bool raw = false;    ///< with plain: the source of a Markdown text (MdRaw.h)
    std::vector<std::string> links;  ///< link targets and image sources
    std::vector<bool> wikiLinks;     ///< per link: it is a [[wiki link]]
    bool numberSections = false;     ///< `numbersections: true` in the front matter
    std::vector<Label> labels;       ///< in the order of the text (headings, figures, equations, tables)
    std::vector<Use> uses;
    std::vector<Step> steps;
    std::map<int, std::vector<Run>> alts;  ///< the formatted alt text of the image links (while parsing)
};

namespace refs {
struct Numbers;
}
/// Parse a Markdown text (UTF-8). Never fails: anything is some Markdown. `numbers`: what a part of a text knows of the
/// rest (MdReferences.h); null: what its first line says.
Document parse(std::string_view source, const refs::Numbers* numbers = nullptr);

/// Where a top-level block is in the source: whole lines, [begin, end). What matters most is where each block begins
/// (splitting pages, editing): the lines between two blocks (blank lines) are after the end of the one before.
struct BlockSpan {
    size_t begin = 0;  ///< the start of its first line
    size_t end = 0;    ///< the start of the line after its last one
};
std::vector<BlockSpan> topLevelSpans(std::string_view source, const Document& doc);

/// The text of the runs, joined (as shown).
std::string plainText(const Block& block);

}  // namespace xqt::md
