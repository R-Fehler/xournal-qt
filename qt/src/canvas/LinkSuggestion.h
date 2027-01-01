/*
 * xournal-qt: the documents offered while a [[link is typed (qt/docs/features/links.md, "Typing a link"). The window
 * knows them (LinkSuggestions.h); the editors of the page and of the source ask for them.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "MdObsidian.h"

namespace xqt {

struct LinkSuggestion {
    std::string name;    ///< the document's, or the alias found
    std::string detail;  ///< its folder; of an alias the document's name
    std::string text;    ///< what is put in place of the "[[" and what follows it
};

using LinkSource = std::function<std::vector<LinkSuggestion>(const md::obsidian::TypedLink& typed)>;

}  // namespace xqt
