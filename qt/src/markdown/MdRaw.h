/*
 * xournal-qt: a Markdown file shown as its source (qt/docs/features/md-editor.md, "The source"): line by line as it is,
 * like a plain text (MdDocument.h, isPlain), with the Markdown in colours.
 *
 * Each page's slice starts with a marker line of its own (a comment, never in the file: md::join takes it away). A page
 * that starts inside a fenced code block says so in it, with the fence and its language, so the page is coloured without
 * the ones before it.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "MdDocument.h"
#include "MdHighlight.h"

namespace xqt::md::raw {

constexpr std::string_view MARKER = "<!-- xqt:plain markdown -->";
/// How the marker of a page that goes on begins: "<!-- xqt:cont plain markdown -->", or with
/// " fence=```cpp" before its end.
constexpr std::string_view CONTINUATION = "<!-- xqt:cont plain markdown";

/// Whether a slice is the source of a Markdown text (it starts with one of the marker lines above; isPlain, too).
bool isRaw(std::string_view slice);
/// The marker line (with its line break) of the page after this slice.
std::string continuation(std::string_view slice);

/// The Markdown of a slice as it is parsed, as long as the slice (a place in one is the same place in the other): its
/// marker line and the code it goes on with from the page before are blanks. Any other text: as it is.
std::string asMarkdown(std::string_view slice);
/// The slice parsed as the Markdown it is (its headings, tasks, bookmarks, …); any other text as parse() does. The
/// drawing of a slice goes by parse(): its lines.
Document parseContent(std::string_view source);

/// A link in a slice, with its marks: "[text](address)", "[[page]]", an address, "[name]: address".
struct LinkPlace {
    size_t begin = 0;
    size_t end = 0;
    int link = -1;  ///< index into Drawn::links
};
/// What a slice is drawn with.
struct Drawn {
    std::vector<CodeSpan> colours;  ///< bytes of the slice, sorted, none over another
    std::vector<LinkPlace> places;
    std::vector<std::string> links;  ///< as Document::links, then those of the "[name]: address" lines
    std::vector<bool> wikiLinks;
};
/// The colours and links of a slice (nothing for another text).
Drawn drawn(std::string_view slice);

}  // namespace xqt::md::raw
