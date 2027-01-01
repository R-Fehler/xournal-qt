/*
 * xournal-qt: a Markdown file (.md) or a text file as a document (qt/docs/features/md-editor.md).
 *
 * The file's text is the page's Markdown text of a new document of plain A4 pages: it flows over the pages as a
 * Markdown text written on a page does (MdPaginate.h, MarkdownSession.h), each page holding its part in a box at the
 * page margins. Edited, the text is written back to the file (DocumentSession::setTextFile, TextFile.h), never as a
 * .xopp. The library's cover of a .md is the first page of this document.
 *
 * A text or code file shown read-only is one fenced code block (monospaced, highlighted by its extension).
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <optional>
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include "filesystem.h"

#include "MdLayout.h"

class Document;

namespace xqt {
class DocumentSession;
class TextFile;
}  // namespace xqt

namespace xqt::MarkdownFile {

/// At most this much of a file is read (a longer one: its start, cut at the end of a line).
constexpr size_t MAX_BYTES = 2 * 1024 * 1024;
/// Plain A4 pages (points)
constexpr double PAGE_WIDTH = 595.276;
constexpr double PAGE_HEIGHT = 841.89;
/// How high the text may go on a continuous page (DocumentSession::isTextContinuous): as high as it is.
constexpr double CONTINUOUS_FRAME = 1e9;

/// The text of a Markdown file (UTF-8, without a byte order mark): at most `maxBytes` of it, cut at the end of a
/// line. Empty if it cannot be read. `cut`: whether the file is longer.
std::string read(const fs::path& file, size_t maxBytes = MAX_BYTES, bool* cut = nullptr);

/// A text or code file as a Markdown text that shows it as it is: one fenced code block (a fence longer than any run
/// of backticks in it), in the language of its extension for highlighting (none for .txt and the like). At most
/// `maxBytes` of it, cut at the end of a line (`cut`: whether the file is longer).
std::string readAsPlainText(const fs::path& file, size_t maxBytes = MAX_BYTES, bool* cut = nullptr);
/// The Markdown text that shows `text` as it is (see readAsPlainText).
std::string plainText(const std::string& text, const std::string& language);

/// How the text of a Markdown file is drawn.
md::Style style();
/// The same for the text of this Markdown file (in an Obsidian vault some of it is read differently: readAsIn).
md::Style styleFor(const fs::path& markdownFile);
/// Set what the Obsidian vault the file is in says of its text (md::Style::vault, lineBreaks); in none: nothing of it.
void readAsIn(md::Style& style, const fs::path& markdownFile);
/// How the text of this file is drawn while it is edited: a Markdown file as style(); a plain text file as it is,
/// monospaced (plainStyle()).
md::Style style(const TextFile& file);
md::Style plainStyle();
/// A Markdown file shown as its source (MdRaw.h): as a plain text, in colours.
md::Style sourceStyle();
/// How the text of the file this session edits is drawn now (DocumentSession::isTextSource).
md::Style style(const DocumentSession& session);

/// The document that edits a text file: its text on plain A4 pages, or on one continuous page as high as the text
/// (at least A4).
std::unique_ptr<Document> textDocument(const TextFile& file, bool continuous = false);
/// The height of a continuous page for a text as high as `textHeight`.
double continuousHeight(double textHeight);
/// Switch a text file's document between pages and one continuous page: its pages are made anew from the text
/// (the text written on the canvas ends first; the undo history starts anew, the text stays as it is).
void relayout(DocumentSession& session, bool continuous);
/// Show a Markdown file as its source, or formatted again: its pages are made anew from the text, which stays as it
/// is. One undo step (the steps before stay: undo shows the text as it was when they were made).
void showSource(DocumentSession& session, bool source);
/// The pages of a text file's document get this text (one undo step, as an edit): e.g. the file as it is on disk
/// now. Text written on the canvas ends first.
void setText(DocumentSession& session, const std::string& text);

/// A new document showing `source` on plain A4 pages (at most `maxPages`; the rest is left out), drawn in `style`
/// (a plain text: style.plain). Any thread.
std::unique_ptr<Document> document(const std::string& source, size_t maxPages = static_cast<size_t>(-1));
std::unique_ptr<Document> document(const std::string& source, const md::Style& style,
                                   size_t maxPages = static_cast<size_t>(-1));

/// A text document of notes (qt/docs/features/md-pdf.md): `source` on plain A4 pages as document() makes it, with the
/// page's Markdown text on page 1 even when it is empty (the box makes it a text document: typing goes into it).
std::unique_ptr<Document> notesDocument(const std::string& source);

/// Where the part of the text on each page of a document made by document() begins (bytes of the text), from its
/// pages as they are now.
std::vector<size_t> pageStarts(Document& doc);
/// The page of a document made by document() that shows byte `offset` of its text (0 if it shows none).
size_t pageOf(Document& doc, size_t offset);

/// Where byte `inBox` of the page's text box is in the text of the file this session edits; nothing while the pages do
/// not show its text as it is now (it is written beside them, and they follow a moment later).
std::optional<size_t> offsetOf(DocumentSession& session, size_t page, size_t inBox);

}  // namespace xqt::MarkdownFile
