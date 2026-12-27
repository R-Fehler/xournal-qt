/*
 * xournal-qt: the small set of HTML a Markdown text may use for what Markdown has no syntax for
 * (qt/docs/features/markdown-boxes.md, "HTML"):
 *  - in a text: <span style="color: …; font-size: …">, <sub>, <sup>, <mark>, <u>, <br>;
 *  - as blocks: <figure> with a <figcaption>, <details> with a <summary>, and <img> in a <figure>.
 *
 * The text keeps its HTML as it was written (it is only drawn differently). A tag is only read when it has its closing
 * tag in the same text; everything else stays what it was: text. There is nothing to run or load: attributes other
 * than those above are not looked at (no scripts, no event handlers, no url() in a style), and a picture's address
 * goes the way of every picture (a web picture is loaded on request only, MdImages.h).
 *
 * Qt-free (the page renderer, worker threads).
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "MdDocument.h"

namespace xqt::md::html {

struct Tag {
    std::string name;  ///< lower case
    bool closing = false;
    std::vector<std::pair<std::string, std::string>> attributes;  ///< names in lower case, values without quotes

    const std::string* attribute(std::string_view name) const;
};

/// One whole tag, "<…>" (nothing around it).
std::optional<Tag> parseTag(std::string_view text);

/// What of a `style` attribute is used.
struct SpanStyle {
    std::optional<uint32_t> color;  ///< 0xRRGGBB
    std::optional<TextSize> size;
};
/// "color: #c00; font-size: 14pt": colours as #rgb, #rrggbb, rgb(r, g, b) and the common names; sizes in pt, px, em,
/// rem and %. Other properties are not looked at.
SpanStyle parseStyle(std::string_view css);

/// Read the HTML of a parsed text (md::parse calls it): the tags in the runs of its blocks become the formatting of
/// the runs between them, the HTML blocks made of <figure> and <details> get the blocks in them as children.
/// `parseInner`: a part of an HTML block as a parsed text, its HTML not read yet.
void resolve(Document& doc, const std::function<Document(const std::string&)>& parseInner);

}  // namespace xqt::md::html
