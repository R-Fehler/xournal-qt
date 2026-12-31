# The `.md` editor

Markdown files (`.md`) are documents of their own: opened from the library (or with Open, or on the command line),
they are written in on their pages, and saving writes the text back to the file. Never a `.xopp`: ink never goes
into a `.md`. Plain text files (`.txt`) are edited the same way, as plain text (below).

## Writing
- The file's text flows over plain A4 pages as the page's Markdown text (see
  [markdown-boxes.md](markdown-boxes.md), "Flowing onto pages"). It is written as a Markdown text on the page: the
  block with the cursor shows its Markdown (the marks dimmed), the others are shown formatted, and the pages follow
  while typing. All keys of the Markdown text written on the page work (Enter continues a list, Ctrl+B / I / E / K,
  Ctrl+1 / 2 / 3 / 0, Tab / Shift+Tab, …). **Enter** in a paragraph is a line break of the same paragraph (two
  spaces at the line's end, as Markdown needs: a single newline shows as a space), and Enter at once again, on the
  empty line, makes it a new paragraph; Shift+Enter starts a paragraph at once. One rule on every device, as note
  apps do it (a phone's keyboard has no Shift+Enter). After a heading, a code fence, a table or a formula block Enter
  starts the next block. Formulas (`$…$`, `$$…$$`) are drawn, and the block with the cursor
  shows their source ([markdown-boxes.md](markdown-boxes.md), "Math"). So are images (`![](../name.assets/…)`,
  [md-images.md](md-images.md)).
- **Whatever the tool**, the pen and the mouse put the cursor where they press, and a drag selects. A finger
  scrolls; a tap with a finger puts the cursor there too. Ctrl + click (and a finger tap) on a link follows it.
- Typing without a cursor starts writing at the top of the page in view.
- The mode switcher makes the file read only and written again ([zen.md](zen.md), "Read only"): no format bar, no cursor;
  its text can be selected and copied as it is drawn.
- The toolbox and the top bar have no ink tools for a text file (pen, eraser, shapes, colors, sizes, add page); page operations
  (insert, delete, move, paste pages, backgrounds, images, chapters) do nothing: the pages are the text's.
- The formatting bar (below) is shown for a `.md`; a `.txt` has none.
- Backspace right after the mark of an empty list item or quote line (`- `, `1. `, `- [ ] `, `> `) removes the
  whole mark (as in Ghostwriter).
- Bookmarks are lines `<!-- xqt:bookmark label -->` before the block they mark ([bookmarks.md](bookmarks.md),
  "Markdown"). Such a line is not drawn and takes no room; the cursor goes past it, and Backspace / Delete next to it
  remove the whole line. "Bookmark this page" (page menu, ⋮) writes one as a step of the text being written.
- Undo / redo (Ctrl+Z / Ctrl+Shift+Z and the undo and redo buttons) go step by step through the text being written (a
  word, a line break, a deletion); the buttons are active when there is a step to undo or redo. The editor keeps
  changes, not copies of the text, so a long file stays cheap.

## Formatting bar
The tools for writing without knowing Markdown's marks. In a `.md` they are a row under the top bar, there all the
time; the source beside the page has the same row above it. For Markdown written on a page of notes (the page's text
and Markdown text boxes) they are on the toolbox, where the pens are otherwise ([toolbox.md](toolbox.md), "A set for
each mode"); on a phone with the soft keyboard open, in the row right above the keyboard. Grouped as in Typora,
Obsidian and Zettlr:
- **¶, H1, H2, H3** (four buttons): paragraph, heading 1, 2, 3 (Ctrl+0 / 1 / 2 / 3). The button of the level of the line with
  the cursor is highlighted.
- **Marks in the text**: bold (Ctrl+B), italic (Ctrl+I), strikethrough, code (Ctrl+E), link (Ctrl+K), formula
  (`$…$`). Around the selection (on each of its lines, not around the spaces); without a selection the empty marks
  go in with the cursor between them. On text that has the mark (the cursor in it, or it selected, with its marks or
  not), the mark goes. A link around a selected text selects the address to type (`[text](https://)`); a selected
  address becomes the target (`[](../address)`); on a link, Link makes it its text again.
- **Size and color** (the "A" with a color bar; on the rail an A over a line): below.
- **Marks of the lines**: bullet list, numbered list, check boxes, quote, for every line of the selection (empty
  lines are left out; a quote goes on over them with `>`). If all of them have it, it goes; else they all get it (a
  list mark or heading they had is replaced; a numbered list goes on from the item before it). The quote stays when
  a line becomes a heading or a list item.
- **Blocks**, on lines of their own with a blank line before and after (on an empty line; before the line when the
  cursor is at its start; else after the line): code block (a menu of languages; selected lines go inside the fence),
  table (below), formula block (`$$` lines), calculation (a cell whose lines are calculated,
  [calc-cells.md](calc-cells.md)), image (a file picker: the
  picture is copied into `name.assets/` and linked at the cursor, [md-images.md](md-images.md)), footnote (a mark at
  the cursor, its text at the end, [md-references.md](md-references.md)), horizontal rule and page break (below), each a button of its own where there is room; else in the **Insert** menu (below).
- **Pictures**: Ctrl+V with a picture on the clipboard saves it as `name.assets/image-YYYY-MM-DD-HHMMSS.png` and
  links it at the cursor; picture files dropped on the page are copied there and linked. One undo step each; undo
  leaves the files. A right click or a long press on a picture opens its menu: its path, open it elsewhere, crop, rotate
  and resize ([md-images.md](md-images.md)).
- The buttons show what is at the cursor: bold, italic, …, the list, quote, code block, table. It is worked out from
  the cursor's line (and the fences before it), not from the whole parse.
- Every tool is one undo step, as are the keys; they are the same operations (`md::format`). The tools do not take
  the keyboard focus: the text keeps it (and the on-screen keyboard stays).
- **Where the room is short** ([adaptive-layout.md](adaptive-layout.md), "The format bar"): on a
  desktop or a tablet the bar takes the richest form that fits, never scrolling: first the blocks go into an
  **Insert** menu ("+ Insert": code block ▸ languages, table, formula block, calculation, image, footnote, rule, page break), then "Insert"
  loses its word (a "+"), then ¶/H1/H2/H3 become one button with the level at the cursor and a menu. The marks and
  the lists always stay in the row. On a phone the row scrolls sideways instead, with fading edges where there is
  more. A finger held on a button shows its name. In the touch profile the level buttons are 40 px wide.

### Size and colour of a text
The "A" button opens the sizes (8 to 48 points) and the colours of the palette chosen in Settings → Pen → Colors (its
ink colours, by role). A colour goes on the selected text, and the choice stays open, so a text can get
both; **Normal** gives the text's own size or colour again. The button's bar shows the colour at the cursor, and the
size and colour there are marked in the choice. The text keeps the keys.

**A text on a page** (a text box, a note, a comment, the page's text) has a font size, the one Xournal++ knows too: a size
sets that, for the whole text, and no HTML is written (5 to 7 points are offered as well). A size written as HTML at the
selection gives way to it. The editor beside the page has its own "Size" field, so its "A" offers colours only.

**In a `.md`** there is no font size to set, so a size goes on the selected words. Markdown has no syntax for it, nor
for a colour (anywhere), so these are written as HTML that Pandoc keeps:
`<span style="color:#c62828;font-size:14pt">word</span>` ([markdown-boxes.md](markdown-boxes.md), "HTML"). One span
holds both. A selection over several lines, or over the end of a bold text or a link, gets a span for each piece, as
a span cannot cross them; colours inside the selection give way to the new one; in the middle of a coloured text,
"Normal" ends the span before and starts it again after. In code and formulas nothing is done (they show what is
typed). A colour does not follow the palette when another one is chosen: the file holds the colour.

### Tables
The table button opens a table editor: the table at the cursor, or a new one (a header and two rows of three
columns). The cells are a grid of text fields:
- Tab / Shift+Tab: the next / previous cell (Tab in the last cell adds a row); the arrows go to the cell next to it
  at the edge of a cell's text; Enter goes to the cell below; Ctrl+Enter is OK.
- Rows and columns: add below / right, remove (the buttons), and in a menu of a cell (right-click, press and hold)
  or of a row's or column's head: row above / below, column left / right, remove, alignment. The header row stays.
- A column is aligned left, centered or right (`:--`, `:-:`, `--:`); again: no alignment.
- The current row and column are tinted, their heads marked, and named above the grid ("Row 3, Column 2").
- OK writes a GFM pipe table, the columns padded with spaces to line up (wide characters count twice), over the
  table at the cursor or as a new block, as one undo step. A `|` in a cell is written `\|` (and read back as `|`); a
  line break in a cell is `<br>`; inline Markdown in a cell stays as it is typed. Cancel (or Escape) changes nothing.

### Page breaks
The page break is `<div style="page-break-after: always"></div>` (as Typora, Pandoc and most Markdown-to-PDF tools
read it; `break-after: page` too). The pages of the text end after it when the text before it fits (otherwise the
text is split as always and the page with the break ends after it); one at the top of a page is ignored (no empty
page). It is not drawn; the block with the cursor shows its source as any block. On one continuous page it does
nothing. Code: `MdPaginate.cpp` (`paginate`), `text::pageBreak`.

Code: `qt/src/markdown/MdFormat.*` (the tools as changes of the text, the state at the cursor, `md::table`),
`MarkdownEditor::applyEdit`, `qt/src/app/AppMarkdownFormat.cpp`, `qml/MarkdownFormatBar.qml`,
`qml/MarkdownTableEditor.qml`.

## New Markdown file, new text file
The library's new button (the file with a plus) opens a menu: **New document…** (notes), **New
Markdown file…** and **New text file…**. The last two ask for a name and make an empty `name.md` / `name.txt` in the
current folder (a name that is taken becomes "name (2)"; a `.md` also avoids the name of a `.xopp` or PDF there),
open it and put the cursor in it.

## Pages or one continuous page
Text files are on A4 pages by default (the native feel; the pagination of the Markdown boxes). The layout menu of
the page / zoom pill (press and hold, or right-click, the layout button) has **Text on pages** and **Text on one
continuous page**: the whole text on one page of A4 width that grows and shrinks with it (at least A4 high), with
no page breaks. It is a setting for all text files (`textContinuous` in the `xournalQt` part of the settings);
switching it lays the current text document out again (the text being written ends and its undo history starts
anew, the text stays as it is); other open text documents keep their layout until they are opened again. The menu
shows how the current one is laid out. Print and PDF export print what is shown (one long page when continuous).

The continuous page does not split the text (`md::onePage`), and its whole text is parsed and laid out again on
every key. The Pango layouts are shared through a per-thread cache in `md::layout` (keyed by a block's text,
formatting and options; two generations of 1,500), so only the block that changed is shaped anew: 20 keys in a
13-page file took 1.4–1.8 s before and 0.56–0.62 s after, against 0.36–0.42 s on pages (under load 9–11, so
ranges). `XQT_BENCH_TEXT=1 xqt-canvas-tests --gtest_filter='TextDocumentTest.bench*'` measures it. What is left is
md4c's parse and the layout pass over the whole text.

## The source
**Markdown source** (the Markdown sign on the page / zoom pill, beside the mode; on a phone ⋮ → Document) or **Ctrl+Shift+M**
shows the source of a `.md` in the [source editor](source-editor.md), at the left of its formatted pages; again, and it goes. Where
there is no room for both (under 720 px) it covers the pages. It works while writing and, not to be changed, in read only.

- **The pages follow the text** a moment after typing (a long text a little later, one of over 300,000 letters when they are
  printed or read). They are not written on meanwhile. A click or a tap on them puts the cursor into what is there; the cursor's
  place is kept in view on them. A check box on them can be ticked, a link followed.
- **Writing**: the formatting bar works in the source, and so do pasted pictures and links, find and replace, bookmarks and to-dos.
- **The cursor** goes along, both ways. Switching does not change the file.
- **Undo** goes step by step in the source while it is shown. Formatted again, one step takes back what was written in it.
- It is the tab's, not a setting: a file opens formatted. **Print and PDF export give the formatted pages.** The divider between
  the source and the pages is remembered for the size of the window.
- Not for a file that opens read-only (over 2 MB, not UTF-8, not writable).

`DocumentSession::setSourceBeside` makes the session keep the text itself (`keepsSource`); `SourceControl` (`app.sources`) has its
editor's document and lets the pages follow (`TextSource`, through a `MarkdownSession`); `TextPanel.qml` shows it.

**The way before this** wrote the source on the A4 pages: `MdRaw.h`, `MarkdownFile::showSource`, `CanvasView::showTextSource`. The app does not
use it any more; the code and its tests stay until the author has tried the new one with touch ([TODO.md](../../../TODO.md)).
`raw::drawn` still gives the editor its colours. Tests of the new one: `TextPanelTest.*` and
`HomeScreenMarkdownTest.aMarkdownFileIsWrittenAndCopiedAsItsSource` (`-L ui`), `LibraryFilesTest.*Source*` (`-L shell`).

## Plain text (`.txt`)
A `.txt` opens in the [source editor](source-editor.md), which fills the window: no Markdown, no colours, but lists that go on and
pairs. Saving has the same guarantees as for a `.md`. **Its pages** are made of the text for the sidebar, for print and PDF, and for
read only, which shows them: every line as it is, in a monospaced font (10 pt, so columns line up), wrapped at the page's
width.

In the engine, a plain text is a page's slice that starts with the line `<!-- xqt:plain -->` (a continuing page:
`<!-- xqt:cont plain -->`), a Markdown comment that Xournal++ shows as it is: `md::parse` then makes a paragraph of
one run per line (no md4c), `md::layout` puts the lines below each other in the box's font, and the pages split
between lines (or within a line longer than a page). `md::join` takes the marker away again. The empty line after
the last line break takes room only while the cursor is on it.

## Other text files (code, LaTeX, JSON, …)
They open read-only (one code block, highlighted by its extension), with a note that offers **Edit
anyway** (also in ⋮ → Document). The first time for a file it warns: "This file is edited as plain text; the app does
not know its format…" (OK / Cancel). OK opens it in the source editor (in the same tab), with its language's colours and the indentation it has, and the file opens for
editing from then on without asking; the accepted files are listed in the config folder
(`~/.config/xournal-qt/edit-as-text.json`, the last 500). A file that is not UTF-8, is over 2 MB or cannot be
written says why and stays read-only.

## Find and replace
The search bar (Ctrl+F) has a second row for replacing wherever text can be written: a `.md` or `.txt` that is
edited, a PDF text document, and notes with Markdown text on their pages (the page's text, Markdown text boxes,
sticky notes' texts). **Ctrl+H**, the bar's replace button (beside ✕) or ⋮ → **Find and replace** open it, with the
cursor in the search field (in the replace field when there is a text to find). Documents shown read-only (a file that
cannot be written, a code file before "Edit anyway"), PDFs and notes without Markdown text, and reading mode have no
replace row: there Ctrl+H opens the search alone. With the toolbox the search is a command of a text document's format
bar (qt/docs/features/toolbox.md); find and replace adds no button to that bar's ladder, only the row, the bar's button and the
⋮ entry.
- **Options**, in the row; the search takes them while the row is shown (its marks and count follow at once; never the
  fuzzy syntax then, the Fuzzy toggle is hidden): **Aa** match case, **ab** whole words (not next to a letter or
  digit), **.\*** a regular expression (Perl syntax; in the replacement `$1`…`$99`, `${name}` and `\1`…`\9` are its
  groups, `\n` a line break, `\t` a tab, `$$` and `\\` a dollar sign and a backslash). An expression that is not valid
  is not searched; the bar says why (in red, the tool tip has the whole reason). Closing the bar ends them.
- **Replace** (Enter in the replace field) replaces the current hit and makes the next one current, scrolled to;
  without a current hit the first from the page in view is shown first. **All** (Ctrl+Enter) replaces every match in
  the document as one undo step; a snackbar says how many, with Undo.
- What is replaced is the **source**, the Markdown as written; the search finds the text as it is shown. Replace takes
  the match of the source that is drawn where the current hit is: a bold `**cat**`, a heading, a link's text, inline
  code are replaced inside their marks. A hit without such a match is passed over and the next one becomes current
  (the snackbar says so): PDF text, handwriting, a plain text box of Xournal++, or a phrase across formatting (`a **b**`
  searched as "a b"). The source is matched as close to the search as a source allows: case-insensitive unless asked,
  the query trimmed, a space in it matching the line break between the lines of a paragraph (not a blank line). The
  app's own comments (`<!-- xqt:… -->`: bookmarks, continued pages) are never changed; text on hidden layers neither.
- While text is written on the page and only that text has matches, Replace and All are steps of the text being
  written (Ctrl+Z in it; the cursor stays in it). Otherwise the writing ends first and the replacement is an undo step
  of the document: All over several texts (a text over many pages, boxes, notes) is one step, and a text that grows
  gets pages as when typing (undo takes them away again).
- **The source beside the page** (the Markdown panel): while it is open, Replace and All work on its text: Replace
  replaces the selection when it is a match and selects the next one (from the top again after the last), All
  replaces every match in it; each is one undo step of the source, the keys stay in the bar, and the page follows as
  when typing (Cancel in the panel drops them with the rest).

Code: `qt/src/session/TextReplace.*` (the matches in a source, the replacement's groups), `TextMatch.*` (the search's
options, `CaseSensitive` and `Regex`), `qt/src/canvas/FindReplace.*` (the texts of a document, Replace all as one undo
step, the current hit to its match by where both are drawn: `md::sourceRects`), `MarkdownSession::beginText`,
`qt/src/app/AppReplace.cpp`, `AppController::replaceInSource` (`AppMarkdownFormat.cpp`), `qml/SearchBar.qml`. Tests:
`TextReplace.*`, `TextMatch.optionsOfTheFindAndReplaceBar`, `DocumentSearchTest.optionsOfTheFindAndReplaceBar`
(`-L session`), `FindReplaceTest.*` (`-L canvas`), `MainWindowTest.findAndReplaceInAMarkdownFile` (`-L ui`).

## Saving
- Save (Ctrl+S, the save button, the question when closing) writes the text back to the file, in the background
  like every save. Unchanged text is written byte for byte as it was:
  - the bytes before the first change and after the last one are the file's own: a byte order mark, `\r\n` line
    ends, a missing newline at the end stay;
  - the changed part is written with the line ends the file mostly has (`\r\n` in a Windows file);
  - a file with both kinds of line ends and changes far apart can get the main kind in the lines between them.
- It is written atomically: to another name first, then renamed over the file (Qt's `QSaveFile`; a symbolic link
  stays and its target is written; a folder that cannot be written in, with a file that can, is written in place).
- The modified dot follows the text: typing and undoing back to the saved text is not modified.
- Autosave (the setting's interval) and crash recovery keep the **text**, in the app's cache
  (`~/.cache/xournal-qt/autosaves/<pid>-<n>.autosave.text`, `….emergency.text`), never next to the file. After a
  crash the tab is offered for recovery like any document; recovered, it is the file with the text it had
  (modified). Saving removes the autosave.
- A file that cannot be edited opens read-only, with a note saying why: not UTF-8, bigger than 2 MB, or
  a file that cannot be written.

## Open externally
Every file the app does not keep as a `.xopp` or PDF (a `.md`, a `.txt`, another text file, an image being written
on) has **Open externally**: a button in the top bar (an arrow out of a box), an entry in ⋮ → Document, and "Open
externally" in the library card's menu (Markdown, text and other files, images; a `.xopp` that annotates an image hands
over the image). It hands the file to the app the system has for it (`SystemApps`: `xdg-open` on Linux). A text file
with unsaved changes asks first: **Save and open**, **Open without saving** or Cancel. When the other app changed
the file, the tab reads it again (below) as soon as the window is looked at again.

## Edit as notes
A `.md` has **Edit as notes** (a button in the top bar, a notebook with a pen, and ⋮ → Document): it makes a new
document of notes from the text as it is now, in a new tab next to the `.md`: the same A4 pages with the text as the
page's Markdown text flowing over them (a Markdown box per page, drawn formatted; the text tool edits it as in any
`.xopp`), and the pen writes on top of it. The `.md` stays as it is; ink never goes into a `.md`. The new tab is
titled `name.xopp`, counts as unsaved until it is saved (closing asks), and saving suggests `name.xopp` next to the
`.md`.

**Open as PDF document** (⋮ → Document of a `.md`) does the same and saves the notes at once as a PDF text document next
to the `.md` (`name.pdf`, or `name (2).pdf`): a PDF with notes that also carries the text as `name.md` inside
([md-pdf.md](md-pdf.md)). The `.md` is not touched.

**In the library the two are two cards** ("MD" and the notes), not one: after "Edit as notes" they go their own
ways (the `.md` is edited as text, the `.xopp` with ink and its own Markdown text), so neither is the other's
background, unlike a PDF or an image and its `.xopp`.

## Share
Share… (⋮, the tab menu, a `.md` or text file card in the library) offers a text file as **the file itself**:
shown in the file manager, or copied to the clipboard as a file; unsaved changes are saved first. There is no "PDF
with notes" and no "For Xournal++" for a text file, and no Save as (with its file types): a text file is saved as
itself (the library's Rename and Copy give it another name).

## Changed by another program
The file is watched (and looked at when the window becomes active again and when its tab is shown). If another
program changed it (its bytes differ from what was read or saved last; our own saves are not changes):
- without changes here, it is read again at once, and a note says so; the cursor stays where it was;
- with changes here, the window asks: **Reload** (the file as it is now; Undo brings your version back) or **Keep
  mine** (not asked again for that version; saving writes over it).

## Code written on the page

A fenced block of the page's text (` ``` `, also the `calc` and `js` cells) is written as in the source editor
([source-editor.md](source-editor.md)), with its language's rules (`SourceLanguage`) and the keys of Settings → Editor:
brackets and quotes in pairs, Enter and Tab with the indentation, comments (Ctrl+/), lines moved, copied, deleted, selected.
They work between the fences only: a line is never moved out of its block. Each is one undo step.

**The mouse**, in the whole text: a drag selects, two clicks take the word, three the line, Shift+click selects up to there. A
block is drawn with its fences while the cursor is in it, so its lines move a little when it is pressed on: the view goes along, so that
the line stays under the pointer, and until the button is let go no other block changes its look.
Code: `MarkdownEditor::press`, `mouseMoved`, `codeDo`. Tests: `CalcCellsUiTest.theMouseSelectsInACell`, `.aCellIsWrittenAsInTheSourceEditor`.

## Code
- `qt/src/session/TextFile.*`: the file (bytes, byte order mark, line ends, its stamp), `encode` (the bytes for a
  text), the atomic write, `changedOnDisk`.
- `DocumentSession::setTextFile` and the text parts of `DocumentSession.cpp` / `DocumentSave.cpp`
  (`beginTextSave`): the modified state by the text, saving, autosave.
- `qt/src/canvas/MarkdownFile.*`: the document of a text file, `setText` (a new text as one undo step),
  `plainStyle`.
- `qt/src/markdown/MdDocument.*` (`isPlain`, the plain parse), `MdLayout.cpp` (`runPlain`), `MdPaginate.cpp`
  (`Style::plain`): plain text.
- `CanvasView::textMode` / `textPress` / `ensureTextEditor`, `CanvasInput` (`textPress`): the input.
- `qt/src/app/AppTextFiles.cpp`: opening, the file watcher, reloading; `SessionRecovery`: the journal's `text` flag.

## Patterns taken from other editors
- Ghostwriter (KDE, Qt): Backspace on an empty list item removes its mark; reload keeps the cursor position;
  the file watcher with a guard against our own saves.
- QOwnNotes: a note changed on disk without local changes is reloaded silently, with local changes the user
  chooses (Reload / keep).
- Typora / Obsidian's live preview (already in the Markdown boxes): the block with the cursor as source.
- Typora, Obsidian, Zettlr and iA Writer's keyboard bar: the formatting bar's groups, marks toggled on the selection
  or inserted empty, a style menu for the headings; Word and LibreOffice: the table grid (Tab to the next cell, Tab
  in the last one adds a row).

## On the device
- [ ] A phone: the source is reached from ⋮ → Document while writing and in read only; a long press and the knobs select
      in it, and the copied Markdown pastes into another app with its marks.
- [ ] The colours of the source are told apart on a phone in sunlight; the grey marks can still be read.

## Not yet
- Obsidian vault detection and its warnings.
- Table editor: cells of more than one line (a line break is written as `<br>`), moving rows and columns by drag.
- "Save as" for a text file (use the library's Rename / Copy).
