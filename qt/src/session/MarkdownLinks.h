/*
 * xournal-qt: the links in a Markdown text written anew (qt/docs/features/links.md): when the document they lead to
 * moved (shell/LinkRewrite.h), and when the text itself goes into another document.
 *
 * A link's path is relative to the document that holds it. A text copied from one document and pasted into another one
 * (a sticky note, a collected card, a link marker) would lead nowhere there, so the copied document's file goes onto
 * the clipboard with it (HOLDER_MIME) and the paste writes the links as they read from the new place.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <string>
#include <vector>

#include <QString>

#include "filesystem.h"

class Element;
class Layer;
class QMimeData;

namespace xqt::links {

/// One link target to write anew.
struct Change {
    QString from;  ///< as written
    QString to;
    bool wiki = false;
};
/// Change the link targets in a Markdown text: `[t](from…)`, `[t](<from>)`, `[id]: from`, `[[from#…|…]]` (in a table
/// `[[from\|…]]`), and nothing else. Returns how many were changed.
int rewriteMarkdown(std::string& text, const std::vector<Change>& changes);

/// A Markdown text of the document `from` as it reads in the document `to`: its relative links (also those of its
/// pictures, where the picture is there) are written from the new place, a place in `from` itself becomes a link to
/// `from`. Wiki links name a document and stay. `to` empty (a document without a file): absolute paths. `from` empty:
/// the text as it is.
std::string carried(const std::string& text, const fs::path& from, const fs::path& to);
/// The same for a text element (another element: nothing), and for every text of a layer (not on a page yet, or the
/// caller holds the document's lock). True if something changed.
bool carry(Element& element, const fs::path& from, const fs::path& to);
bool carry(Layer& layer, const fs::path& from, const fs::path& to);

/// On the clipboard beside elements and sticky notes: the file of the document they were copied from (UTF-8).
inline constexpr const char* HOLDER_MIME = "application/x-xournal-qt-document";
void setHolder(QMimeData& mime, const fs::path& file);
/// Empty: not known
fs::path holderOf(const QMimeData* mime);

}  // namespace xqt::links
