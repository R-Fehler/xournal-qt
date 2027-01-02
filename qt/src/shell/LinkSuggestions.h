/*
 * xournal-qt: the documents of the library offered while a [[link is typed (qt/docs/features/links.md, "Typing a link"):
 * by their names and the aliases of their front matter.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <vector>

#include "canvas/LinkSuggestion.h"

#include "filesystem.h"

namespace xqt {

class LibraryIndex;

namespace LinkSuggestions {

constexpr size_t LIMIT = 8;

/// Those whose name or alias has what is typed, in a text of the document `from`: names that begin with it first, the
/// closest to `from` first. In an Obsidian vault its documents, written [[name]] or [[name|alias]] (the path if several
/// have the name); elsewhere [name](path).
std::vector<LinkSuggestion> find(const LibraryIndex& index, const md::obsidian::TypedLink& typed, const fs::path& from);

}  // namespace LinkSuggestions
}  // namespace xqt
