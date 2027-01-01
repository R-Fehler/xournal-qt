/*
 * xournal-qt: what Obsidian writes beyond CommonMark and GitHub's extensions (qt/docs/features/obsidian.md):
 *  - ![[figure.png]], ![[figure.png|200]], ![alt|200x100](figure.png): a picture and its size (pixels);
 *  - ![[Note]], ![[Note#Heading]], ![[lecture.pdf]]: an embedded document, shown as a link to it (alone in its
 *    paragraph: as a card);
 *  - > [!warning] Title: a callout (also GitHub's alerts), always open: a page cannot fold;
 *  - ==highlighted==;
 *  - only in a vault (`vault`, a folder with ".obsidian"), where a text means it: %%comments%% and the ids of blocks,
 *    "^id" at the end of one, are not shown; and a single line break is one (md4c reads those, md::parse), unless the
 *    vault is set to "Strict line breaks".
 *
 * md::parse calls `resolve` on the blocks and runs md4c gave, so md4c stays as it is and the text keeps its places. A
 * page's slice carries "vault" and "lines" in its first line (MdReferences.h: Numbers) when it has something they change.
 *
 * Qt-free (the page renderer, worker threads).
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "MdDocument.h"

namespace xqt::md::obsidian {

/// Read it in a parsed text (before its references: a comment has none).
void resolve(Document& doc, std::string_view source, bool vault);

/// Whether a text has something that is read differently in a vault (cheap: a search for the marks).
bool needsVault(std::string_view source);
/// Whether it has two lines right below each other (cheap: also true for a list, a table, code).
bool hasSingleLineBreak(std::string_view source);

/// A file name of a picture, as Obsidian embeds them.
bool isPicture(std::string_view name);

/// What of Obsidian a text uses that is shown as its source here, each once: the languages of its code blocks that
/// Obsidian draws ("dataview", "mermaid", …) and the kinds of media it embeds ("mp4").
std::vector<std::string> notShown(const Document& doc);

/// The colour of a callout of this type (Obsidian's), 0xRRGGBB.
uint32_t calloutColor(std::string_view type);

/// A link being typed: "[[", and what follows it up to the cursor.
struct TypedLink {
    std::string text;      ///< without the "[["
    bool embed = false;    ///< after a "!"
    bool inTable = false;  ///< (a "|" in it is written "\\|" there)
};
/// The link typed at the end of `before` (the text up to the cursor). None in code, after its "|" or "#", or once it is
/// longer than a name.
std::optional<TypedLink> typedLink(std::string_view before);

}  // namespace xqt::md::obsidian
