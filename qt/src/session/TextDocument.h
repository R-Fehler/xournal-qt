/*
 * xournal-qt: text documents in the notes model (qt/docs/features/md-pdf.md).
 *
 * A Markdown text is a flow over a run of pages: the page's Markdown text (MarkdownSession.h), one part per page in
 * the page's box at the margins, the parts after the first starting with "<!-- xqt:cont … -->" (MdPaginate.h). A
 * notes document whose page 1 starts such a flow is a text document; saved as a PDF with notes it is a "PDF text
 * document", which also carries its text as a plain "name.md" for other apps (attachments()).
 *
 * The functions that take a Document read it: the caller holds its lock (shared is enough).
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "model/PageRef.h"

#include "filesystem.h"

#include "MdLayout.h"
#include "MdPaginate.h"

class Document;
class Text;

namespace xqt::TextDocument {

/// The box of the page's Markdown text on this page (at the page's margins; nullptr if none).
Text* pageBoxOf(const PageRef& page);

/// Page 1 starts the page's Markdown text (a notes document that is a text document), or has the empty Markdown layer
/// of an empty one.
bool isTextDocument(Document& doc);
/// Some page has the page's Markdown text (Export as Markdown is offered).
bool hasMarkdownText(Document& doc);

/// The Markdown of the flow that starts on page `first` (its parts joined, without the continuation lines), and the
/// page after its last one (`end`). Empty when the page has no page text. `parts`: what of the text each page holds.
std::string flowText(Document& doc, size_t first = 0, size_t* end = nullptr, std::vector<md::Part>* parts = nullptr);

/// The pages whose bookmarks are the comments of their Markdown (qt/docs/features/bookmarks.md, "Markdown"): the pages
/// of the flow that starts on page 1 (a text document, a .md; not a plain text) are [0, *end). False if none.
bool hasTextBookmarks(Document& doc, size_t* end = nullptr);
/// The bookmarks of those pages read again from their text (MdBookmarks.h: a page's first bookmark comment, its
/// label or the automatic one), into XojPage::bookmark (which the pages sidebar, the contents, the library and the
/// PDF's outline read). Other pages keep theirs. Returns whether one changed. The caller holds the lock (unique).
bool syncBookmarks(Document& doc);
/// What syncBookmarks would change (the pages and their new bookmarks), read under a shared lock.
std::vector<std::pair<PageRef, std::optional<std::string>>> bookmarkChanges(Document& doc);
/// The Markdown of all flows of the document in page order: one flow as it is; several joined with a page break
/// between them (Export as Markdown).
std::string markdown(Document& doc);

/// A place in the document's Markdown (pages' texts and boxes) a link "#…" leads to: a label, a heading, a footnote
/// (qt/docs/features/md-references.md).
struct Anchor {
    size_t page = 0;
    md::Label label;
    bool numberedSections = false;
    md::Rect rect;  ///< its beginning, on the page (points)
};
/// All of them (the texts are read once; the texts must stay as they are while it is used).
class Anchors {
public:
    explicit Anchors(Document& doc);
    /// `anchor`: with or without its "#".
    std::optional<Anchor> find(const std::string& anchor) const;

private:
    struct Box {
        size_t page = 0;
        const Text* text = nullptr;
        std::vector<md::Label> labels;
        bool numberedSections = false;
    };
    std::vector<Box> boxes;
};

/// The page break of the formatting bar (qt/docs/features/md-editor.md, "Page breaks").
constexpr const char* PAGE_BREAK = "<div style=\"page-break-after: always\"></div>";

/// "name.md" for the PDF "name.pdf" (an archive's "name.archive.pdf" too).
std::string markdownName(const std::string& pdfName);

/// A file a PDF with notes carries for other apps, next to its embedded Xournal data.
struct Attachment {
    std::string name;
    std::string data;
    std::string mime;
    std::string description;
    /// PDF/A-3's /AFRelationship in an archive PDF (e.g. "/Alternative")
    std::string relationship;
    /// Its data never changes under its name (a picture): an incremental save keeps the one the file has, and adds
    /// it only when the file has none.
    bool fixed = false;
    /// A recording (qt/docs/features/audio.md): its data is this file (read while the PDF is written, not kept in
    /// memory), and `source` is its name in the document (upstream's fn). Its attachment's name carries its pages, so
    /// it is renamed when they change; it is listed in the marker's /Audio (name, source), not /Files.
    fs::path file;
    std::string source;
};
/// What the PDF `pdfName` written from this document carries for other apps: a text document its "name.md" (the
/// flow) and the pictures its Markdown links to (also in notes), under the paths the links name ("name.assets/…";
/// qt/docs/features/md-images.md). The pictures are found through the roots (md::images): the document's work folder
/// while it is open.
std::vector<Attachment> attachments(Document& doc, const std::string& pdfName);
/// The MIME type of a picture by its name ("image/png", "image/jpeg", …; "application/octet-stream" if unknown).
std::string pictureMime(const std::string& name);

}  // namespace xqt::TextDocument
