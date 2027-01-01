/*
 * xournal-qt: what a paper needs of its text, in Pandoc's and pandoc-crossref's syntax
 * (qt/docs/features/md-references.md):
 *  - a front matter ("---" … "---" at the start), of which `numbersections: true` numbers the headings;
 *  - labels: {#sec:intro} after a heading's text, ![…](…){#fig:gear}, $$…$$ {#eq:balance}, ": Caption {#tbl:x}" beside
 *    a table. What has one is numbered; a picture alone in its paragraph is a figure with its alt text as the caption;
 *  - references: @fig:gear, [@sec:intro], [-@eq:balance], [@fig:a; @fig:b], shown as "fig. 3" and linked to the place;
 *  - footnotes: [^1], and its text "[^1]: …" in a paragraph of its own, numbered in the order they are used.
 *
 * md::parse reads all of it (`resolve`). A page is drawn from its own slice alone (MdPaginate.h), so a slice carries what
 * it needs of the whole text in its first line, a comment (`Numbers`): where the counting is at its start, and the
 * numbers of the labels and footnotes it names that are not on it. The line goes when the slices are joined.
 *
 * Qt-free (the page renderer, worker threads).
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "MdDocument.h"

namespace xqt::md::refs {

/// What the numbers are called where they are shown: the user's choice for the app (Settings → Markdown). The defaults
/// are pandoc-crossref's.
struct Names {
    struct Word {
        std::string one;      ///< "fig." 3
        std::string several;  ///< "figs." 1, 2
        bool operator==(const Word&) const = default;
    };
    Word figure{"fig.", "figs."};
    Word equation{"eq.", "eqs."};
    Word table{"tbl.", "tbls."};
    Word section{"sec.", "secs."};
    std::string figureTitle = "Figure";  ///< the caption: "Figure 3: …"
    std::string tableTitle = "Table";
    bool operator==(const Names&) const = default;
};
/// Texts parsed from now on have these (a layout made before keeps its own). Any thread.
void setNames(Names names);
std::shared_ptr<const Names> names();
/// Changes with them: caches of laid out texts are keyed by it.
uint64_t namesGeneration();
/// What a saved drawing of this text shows of the names: "" with the defaults, or if the text has none of them.
std::string namesIn(std::string_view source);

/// What a part of a text must know of the rest.
struct Numbers {
    bool sections = false;  ///< the headings are numbered
    Counters counters;      ///< before its first block
    /// The numbers of labels ("fig:gear" -> "3") and footnotes ("^1" -> "2") that the part itself cannot tell.
    std::map<std::string, std::string> known;
    bool vault = false;     ///< the text is in an Obsidian vault and has something only read there (MdObsidian.h)
    bool lineBreaks = false;  ///< a single line break of the text is one (in a vault, and the text has any)
};

/// Whether a text uses any of this (cheap: a search for the marks). If not, it is laid out as it always was.
bool mayUse(std::string_view source);

/// What the first line of a slice says of its text (Numbers::vault, Numbers::lineBreaks).
bool inVault(std::string_view firstLine);
bool hasLineBreaks(std::string_view firstLine);

/// Where a front matter ends (the offset after its closing line; 0: the text has none). Its first line is "---", the
/// next one "key: …" (else the "---" is a rule).
size_t frontMatterEnd(std::string_view source);

/// The text with the brackets of its footnotes ("[^1]") made harmless, as long as before (for md4c).
std::string hideFootnotes(std::string_view source);

/// Read the references of a parsed text (md::parse calls it). `given`: from the whole text (paginate); else what its
/// first line says, else nothing.
void resolve(Document& doc, std::string_view source, const Numbers* given);

/// The label a link's target "#…" is about: one with that id, else the heading whose words make that id (as Pandoc,
/// GitHub and Obsidian make them). Null: none here.
const Label* find(const std::vector<Label>& labels, std::string_view anchor);

/// The reference being typed at the end of `before` (the text before the cursor, on its line): "@", "@fig:ge"; empty if
/// there is none ("me@fig" is an address).
std::string_view typedReference(std::string_view before);
/// The labels it may mean: those with an id written in the text whose id begins with it, then those with it in their id
/// or their words, in the order of the text. None when it is a whole id already.
struct Suggestion {
    std::string id;     ///< "fig:gear"
    std::string shown;  ///< "fig. 3", "sec. 1.2"
    std::string text;   ///< the caption, the heading, the formula
};
std::vector<Suggestion> complete(std::string_view source, std::string_view typed, size_t limit = 8);

/// The first line of the slice of the text's first page when it has to carry numbers, or that it is in a vault (a
/// comment, not shown).
constexpr std::string_view FIRST = "<!-- xqt:doc ";

/// The numbers of a whole text for the slices of its pages.
class Text {
public:
    /// `source`: the whole text (parsed here only if it uses any of this). `vault`, `lineBreaks`: as in
    /// Style.
    explicit Text(const std::string& source, bool vault = false, bool lineBreaks = false);
    /// Everything a parse of the text from `begin` on needs; null: nothing (it uses none).
    const Numbers* at(size_t begin);
    /// The continuation lines `prefix` (without numbers) with the numbers the slice [begin, end) needs in its first line.
    std::string withNumbers(const std::string& prefix, size_t begin, size_t end) const;

private:
    bool used = false;
    const std::string& source;
    size_t size = 0;
    Document doc;
    Numbers numbers;  ///< `known`: all of them
};
/// The continuation lines without the numbers.
std::string withoutNumbers(std::string_view prefix);

}  // namespace xqt::md::refs
