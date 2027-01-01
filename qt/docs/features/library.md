# Library and home screen

A **library** is a plain folder of documents that a window works in, like a workspace in an editor. Each window
(process) shows one library. Two libraries mean two windows.

- `xournal-qt` opens the default library `<Documents>/Xournal_Libraries/Default` and creates it if needed.
  `<Documents>` is the user's Documents folder; on Android the phone's `Documents` (with "All files access"; until
  then the app's own folder, which goes with the app: [android.md](../development/android.md), "Where the documents are", which also
  says how the libraries move there safely).
- `xournal-qt <folder> [files…]` opens a folder as library. Any folder with PDFs, `.xopp`, Markdown files or images
  works.
- The library menu (the library's name at the top of the sidebar, below) lists the libraries in `<Documents>/Xournal_Libraries`. The one of
  this window is highlighted; choosing another one opens it in a new window, as do "New library…" and "Open a folder
  as library…". A window never shows two libraries. On Android there is one window: it switches to the other library
  (the open tabs stay), and a folder of the phone's storage needs "All files access" ([android.md](../development/android.md));
  with it, "Open a folder as library…" is the app's own folder list, which also offers the Download folder.
- **Folders elsewhere** (opened as library, not in `<Documents>/Xournal_Libraries`) are marked as such: a folder icon
  instead of the library's on the home screen's library tab (its tip says where the folder is) and in the library menu,
  where their path is a grey line under the name (the home folder as `~`, cut in the middle when long). The library
  menu **keeps** this window's folder in the list ("Keep this library in the list"), so it is there after the window closes,
  or takes it out ("Remove this library from the list"; the folder stays). The list is `libraries/external` in the app's
  settings (`AppController::keepLibrary`); a kept folder that is gone (a disk not mounted) is left out of the menu but
  stays kept. A window started for a folder ("Open a folder as library…", `xournal-qt <folder>`, the file manager's
  action) offers once, in a snackbar on the home screen, to keep it ("Keep in list"), unless it is kept already.
- The Downloads folder is offered there too, as a quick library: all downloaded papers at once (on Android the
  phone's `Download` folder; without "All files access" tapping it asks for that first). Like every library
  it keeps its cache (covers, search index) in `.xournal_library/` folders, so opening it again is as fast as
  any other library. A note in the library says that its files are
  short-lived, and importing or copying documents into it from elsewhere asks first.
- "Copy to…" / "Move to…" can go into another library: the dialog has a library choice above the folders.
  Documents keep their PDF (the .xopp is rewritten), folders keep their subfolders; on another disk a moved folder
  is copied, then deleted.
- Starting the app again for the same library hands the files over to the running window. Each library has its own
  single-instance socket and its own session journal: `session.json` for the default library, else
  `sessions/<hash>.json` in the config folder.

## Documents on disk
- `name.xopp` next to `name.pdf` is **one** document, and it opens as the `.xopp`. A lone `.xopp` (or `.xoj`) or a
  lone PDF is one document too. Older `name.pdf.xopp` files pair with `name.pdf`.
- A **hybrid PDF** (`qt/docs/features/hybrid-pdf.md`) is one document, a PDF that carries its `.xopp`. Next to its `.xopp`
  export for Xournal++ (`name.xopp` with a hidden `.name.pages.pdf`), or the `.xopp` it was saved from and kept, the
  pair is one card that opens the hybrid PDF (such pairs look into the PDF; lone PDFs do not). A `.xopp` changed more
  than a minute after the hybrid PDF (edited in Xournal++) is listed as a document of its own beside it.
  Its search text is its pages' text plus its text elements.
- **Markdown files** (`.md`) are documents: a card with a cover of their start, opened for editing (below). Their
  pictures in `name.assets/` next to them are part of them: that folder is not listed (nor its pictures, in any view
  or the index); renaming, moving, copying, the trash and sharing take it along, and a new name rewrites the
  links to it in the `.md` (and in its open tab) ([md-images.md](md-images.md)). A `name.assets` folder without its
  `.md` is an ordinary folder, and it keeps its name from being given to another document there. A `.xopp`'s
  recordings in `name.audio/` next to it are the same: not listed, not searched, and they go with it
  ([audio.md](audio.md), "Storage").
- **Images** (`.png`, `.jpg` / `.jpeg`, `.webp`, and `.heic` / `.heif` where Qt can read them) are documents: a card
  with a thumbnail. `name.xopp` next to `name.jpg` is one document, like a PDF and its `.xopp`: it opens as the `.xopp`
  (the image is the background of its page). A `.xopp` next to a PDF of its name belongs to the PDF; of several
  images of one name, the first of `.png`, `.jpg`, `.jpeg`, `.webp`, `.heic`, `.heif` pairs (the extension written in
  lower or upper case).
- Cards show what a document is: "PDF", "MD", "IMG" ("✎": with its `.xopp`, or its notes in the PDF). The library
  model has a kind per row (`notes`, `pdf`, `md`, `image`) for a filter by kind; a hybrid PDF is `pdf`, with the
  row's `hybrid` flag set when it is known from the listing (next to its `.xopp` export). What a PDF is comes from the
  index (below).

### Kinds of PDFs
A PDF that is a document's file is one of these, and its card's badge says which (`qt/src/app/qml/DocumentCard.qml`;
the tooltip and the accessible name say it in words):

| Kind (`pdfKind`) | What it is | Badge |
| --- | --- | --- |
| `plain` | a PDF (without our marker) | red "PDF" |
| `notes` | a PDF with notes (a hybrid PDF, [hybrid-pdf.md](hybrid-pdf.md)) | red "PDF ✎" (as a PDF with its `.xopp`) |
| `text` | a PDF text document: a PDF with notes whose page 1 starts the page's Markdown text ([md-pdf.md](md-pdf.md)); it opens with the formatting bar | blue "PDF MD" (as the "MD" of Markdown files), "PDF text document" |
| `archive`, `archive-text` | an archive PDF (PDF/A-3 with its notes), of a text document | "PDF/A ✎", blue "PDF/A MD" |

- **Where it comes from:** the library index keeps it per PDF in `notes.pack` (`pdfKind`), tied to the PDF's stamp
  like the rest of the entry (`LibraryIndex::pdfKind`, a look-up; `PdfKind` in `DocumentFiles.h`). It is found out
  while the index reads the PDF anyway: opening a PDF reads our marker in its catalog (qpdf reads the trailer, the
  cross-reference table, the catalog and the marker, not the pages or the embedded files), which says whether it is
  a PDF with notes, an archive PDF, and whether it carries a `name.md` (listed in the marker's `/Files`): a text
  document. The marker is remembered per file version, so the kind costs no second read.
- A PDF changed by another program keeps its last kind until the index has read it again (its stamp changed). A
  document saved in the app (into a PDF, a new text document, "Open as PDF document", a conversion) is read again by
  the index at once, and its card follows.
- The Recent cards show the kinds of the library's PDFs too (from the same index); a PDF outside the library shows
  "PDF". The tab overview has no badges.
- No PDF is looked into for the "Show" filter: turning "Only PDFs with notes" on for 300 PDFs takes a few ms
  (`XQT_BENCH_KINDS=300 [XQT_BENCH_PDF=<pdf>] xqt-shell-tests --gtest_filter='LibraryKindsTest.bench*'`).
- **Text and code files** (`.txt`, `.tex`, `.py`, `.cpp`, `.h`, `.json`, `.csv`, `.org`, `.rst`, `.yaml`, `.toml`,
  `.sh`, and many more, also `Makefile`, `README`, … without an extension) and **all other files** (Office files and
  the rest) are items too, each known by its whole file name (`report.docx`), when the library's "Show" filter shows
  them (below; off by default). A `.tex` next to its `.pdf` is two cards.
- These files are never shown:
  - `name.xopp.bg.pdf`, an attached PDF. It belongs to its `.xopp` and travels with it.
  - `.name.pages.pdf`, the merged PDF of a `.xopp` with PDF pages pasted from other PDFs (below). It belongs to its
    `.xopp` and travels with it.
  - `name.xopp.bg_1.png`, …: page background images stored with a `.xopp` (upstream's attached images). They belong
    to their `.xopp` and travel with it (rename, move, copy, trash).
  - hidden files: autosaves, `.xournal_library`
  - backups (`~`)
  - `Thumbs.db`, `desktop.ini`
- **Rename / move** rename or move both files. The `.xopp` is loaded and written again with upstream's LoadHandler and
  SaveHandler, so its PDF reference (relative to the `.xopp`) points to the new place; the same for the image a
  `.xopp` annotates. Open tabs and the recent list follow the new paths (below, "Renaming").
- Text and other files are renamed by their whole file name, moved, copied and trashed like documents; a name that is
  taken becomes "name (2).ext".
- **Import / copy** copy a `.xopp` together with the PDF it uses. That PDF is stored as `name.pdf` next to the copy,
  even if it came from somewhere else. A PDF brings the `.xopp` next to it along, as does an image. A folder is
  copied with its whole folder structure (also empty subfolders) and all documents in it (also Markdown files and
  images). Text and other files come along only when the library shows them; hidden folders (`.git`, …) stay behind. A name that is taken becomes "name (2)": taken by
  any document (`.xopp`, PDF, `.md`, image), so a moved `.xopp` never pairs with an image or PDF that was there.
- **Trash** moves the files (or the folder) to the desktop trash.

### Renaming

One rename for every place it is offered: `DocumentFiles::rename` renames the document's files, and then
the search index entry, the reading places and title page (`DocumentPlaces`), the covers, the open tabs, the recent
list and the links to and from it follow (`LibraryModel::followMoves`, `AppController::filesChanged`,
[links.md](links.md)). What is renamed with it:

- a `.xopp` with the PDF (or the image) of its name next to it: both, as one document (the library pairs them; the
  `.xopp` is written again so it points to the renamed PDF). A `.xopp` whose PDF has another name or lives elsewhere:
  only the `.xopp` (its reference to the PDF is written anew).
- a PDF with notes, a PDF text document: the PDF (and its copy for Xournal++ next to it, if there is one).
- a `.md` with its `name.assets/`: both, and its links to the pictures ([md-images.md](md-images.md)).
- a `.xopp` with its recordings in `name.audio/`: both ([audio.md](audio.md)).
- a text or other file: the file.

Where:

- **Library and Recent**: "Rename…" in a card's menu (or F2) asks in a dialog. On the card's **title** (its name and
  the line below it) a **press and hold** (finger or mouse) or a **double click** with the mouse edits the name in
  place: the name selected, a text file's extension beside it as fixed text; Enter renames, Escape or a click
  elsewhere cancels, a name that cannot be used says why (red) and stays. A click on the title still opens the card, a
  moment later (the time a double click may take); the rest of the card works as usual (a tap opens, press and
  hold opens the menu or drags). A folder's title renames the folder.
- **A tab**: a **double click** with the mouse on the title of the tab that is shown edits it in place, the same way
  (the extension stays beside it). A double click on another tab only shows that tab (its first click does). The tab's
  menu (right click, or press and hold with a finger) has **Rename…**, which shows that tab and edits its name.
- **⋮ → Document → Rename…**: a dialog with the name and the extension as fixed text, what goes with it (its PDF, its
  pictures), and why a name cannot be used (OK waits for one that can).
- **The overview of open documents**: a double click (mouse) or a press and hold on a card's title edits it in place;
  Escape cancels the name, not the overview.

The checks, the same everywhere (`DocumentFiles::renameProblem`): no empty name, no `/` or `\`, no hidden name (a
leading dot), not a name another document here has (any kind: `.xopp`, PDF, `.md`, image, a `name.assets` or `name.audio` folder), and
not a read-only file or folder ("read-only: it cannot be renamed"). From a tab, a document being saved at that moment is
asked to wait. A **new document that was never saved** has no file: its rename sets its tab's title and the name it is
saved under ("Ideas" → "Ideas.xopp" in Save as). A new document that shows an image or a read-only file renames that
file, and its pages' image backgrounds follow.

### Markdown files and images, opened
- A **Markdown file** opens for editing ([md-editor.md](md-editor.md)): a new document of plain A4 pages with the
  file's text as the page's Markdown text flowing over them (`qt/src/canvas/MarkdownFile.*`, drawn by our Markdown
  renderer), titled with the file name. It is written in on its pages, and saving writes the text back to the file
  (never a `.xopp`). A file that is not UTF-8, is over 2 MB (then its first 2 MB are shown) or cannot be written
  opens read-only: a note at the bottom left of the page view says why (× closes it for this tab), and
  nothing writes on it. Opening it again shows its tab.
- An **image** opens as a new document with one page that has the image as its background (upstream's image
  background), as big as the image fits into A4's long side, titled with the file name, with a note that saving
  keeps it next to the image; nothing is written until it is saved. "Save" suggests `photo.xopp` next to `photo.jpg`, and the library then shows the two as one card (above),
  which opens the `.xopp`. A PNG or JPEG that needs no turning is used by its path, as upstream refers to background
  images (the `.xopp` stays small); any other image (WebP, HEIC, a photo turned upright by its orientation tag, which
  upstream would show sideways) is stored with the `.xopp` as a PNG of at most 4096 px (`photo.xopp.bg_1.png`,
  upstream's attached image). Code: `qt/src/canvas/ImageFile.*`.
- A **text or code file** opens read-only the same way, as plain text: its text is one fenced code block of the page's
  Markdown text (monospaced, highlighted by its extension where KSyntaxHighlighting knows it; `.txt` and the like
  plain; the fence is longer than any run of backticks in the file, so nothing in it ends the block), flowing over A4
  pages, titled with the file name, with the read-only note. There is no editor for them ("Open with the system app"
  in the card's menu edits them elsewhere). Its card is the first page as it opens (the first lines). An opened text
  file is in the Recent grid like a document. Code: `MarkdownFile::readAsPlainText`.
- A library search hit in a Markdown file opens it with the search active: at the page of the passage with the hit
  (a snippet card, below: its first hit there is the current one).

### PDF pages pasted from another PDF
A `.xopp` has one background PDF, and its pages refer to page numbers in it (that is the format, and it stays
openable by Xournal++). PDF pages pasted from another PDF therefore go into one **merged PDF** per document, which
the document uses as its background from then on. Their text stays searchable and selectable.
- A document that annotates a PDF (`lecture.xopp` + `lecture.pdf`): the hidden `.lecture.pages.pdf` next to it, with
  the lecture's pages followed by the pasted ones. `lecture.pdf` itself is never changed.
- A document that had no PDF: the merged PDF is `lecture.pdf` next to it, so the library pairs the two as one
  document; if that name is taken by another PDF, the hidden `.lecture.pages.pdf`.
- Nothing is written next to the document before it is saved: pasted pages go into a merged PDF in the cache
  (`~/.cache/xournal-qt/pasted-pages`), and saving puts it next to the `.xopp` by the rules above. Closed without
  saving, the document leaves nothing next to it, and the cache copy is removed (also for a document recovered
  after a crash, and when the recovery is declined).
- Every later paste, from any PDF, goes into the same file; the same copied pages pasted again are not added twice.
- The merged PDF is written in the background (qpdf writes the whole file: seconds for a long PDF). The pasted pages
  get their numbers in it at once, since it only grows, and the canvas draws them from the copied pages until it is
  written. A save waits for it; if it cannot be written, the pasted pages keep their PDF page as an image.
  Pages pasted within the same document keep referring to its own PDF pages.
- Saving drops the PDF pages no page shows any more (deleted pasted pages, deleted pages) and renumbers the pages;
  nothing is written when nothing changed. Pages that come back through undo get their PDF pages back (kept in
  memory). "Save as" gives the new name its own copy.
- A save that renumbers the merged PDF the saved `.xopp` refers to writes it as `.<name>.next.pdf` first, writes the
  `.xopp` referring to that, gives the PDF its name (a second link to the same file, renamed over the old one),
  writes the `.xopp` again and removes the other name. A crash at any point leaves a `.xopp` with a PDF that
  matches it; the next save tidies up.
- A merged PDF carries a mark (`/XournalQtPages` in its document information), so a user's own PDF is never
  rewritten. All writes go to a hidden `.….part` file first, which is then renamed over the target.
- The note after pasting says where the pages are kept.

Code: `qt/src/shell/DocumentFiles.*`; the merged PDF: `qt/src/session/MergedPdf.*` (qpdf), `PdfPageKeeper.*`.

### Conflict copies of sync apps
When a document changed in two places before a sync app could pass the change on, the app keeps both: the other
version is a **conflict copy** next to it, named its own way (`qt/src/shell/SyncConflicts.*`):

| App | Conflict copy of `notes.xopp` |
| --- | --- |
| Syncthing | `notes.sync-conflict-20240312-101530-ABCDEFG.xopp` |
| Dropbox | `notes (conflicted copy).xopp`, `notes (Anna's conflicted copy 2024-03-12).xopp`, `(Case Conflict)`, `(Selective Sync Conflict)` |
| Nextcloud, ownCloud (desktop clients) | `notes (conflicted copy 2024-03-12 101530).xopp`, translated (`(Konflikt …)`, `(copie en conflit …)`, …); older ownCloud `notes_conflict-20240312-101530.xopp` |
| Seafile | `notes (SFConflict anna@example.org 2024-03-12-10-15-30).xopp` |
| OneDrive | `notes-DESKTOP-AB12CDE.xopp` (Windows' default computer names only) |
| others (FolderSync, Autosync, …) | a word for "conflict" in parentheses before the extension |

- The library shows a conflict copy as a **conflict of its document**, not as a document of its own: an orange badge
  "Conflict" ("2 conflicts") on the document's card. A copy counts only when its document is in the same folder
  (`Essay (conflict theory).pdf` alone is a document). Copies of any file of a document count (the PDF of a
  `.xopp` + PDF pair too). They are not in the search index. (`DocumentFiles::scan`, `DocumentItem::conflicts`.)
- The badge opens **"Sync conflict"**: the document and each copy with the app, when it was changed and its size.
  **Compare** opens both side by side: the document as the tab, the copy as its reference (the reference view).
  **Keep the document** moves the copy to the trash; **Keep this copy** moves the document's file of that kind to
  the trash and gives the copy its name (a `.xopp` copy keeps the PDF next to it). Where there is no trash (Android)
  the file is deleted, after a question. An open tab of the document then reads the file again (below).

### Files opened from elsewhere

A file given to the app from outside its libraries (the Open dialog, a file manager's "Open with", the command line, a
second start) opens where it is, and is saved there. **The first such file asks once** whether to open it where it is
or to copy it into the library, and says where the setting is; the answer sets it (Esc: where it is). Whoever changed
the setting before is not asked. Files that come before the window wait for the question, which comes after those of the
first start. With **Settings → Documents → "Copy files I open into the
library"** (`copyOpenedFiles`, off by default) it is copied first and the copy is opened:

- The copy goes into the visible folder `Imported/` (a fixed English name, as `Stickers/`) of the **default** library
  (`…/Xournal_Libraries/Default`), whatever library the window shows, as an import does: a `.xopp` with its PDF, a PDF
  with the `.xopp` next to it, a Markdown file with its pictures folder. A name that is taken becomes "name (2)". A
  note says where the copy is; the file itself is not changed.
- **The same file opened again** opens its copy, with what was written on it. Which file a copy came from (its path,
  size and time of change) is kept in the default library's config folder (`imported.json`).
- **A file of the same name is in the library already** (the copy was moved to another folder, or the file was changed
  since): the window says where it is, and whether it is the same file (name and size) or only the name is the same (an
  edited version), and asks: **Open the existing one**, **Import another copy**, or Cancel (nothing is opened). Looked
  through: the default library and the one shown, with all their folders; of several, one with the same size, else the
  one changed last. A copy that was renamed is not found: the file is copied again.
- Opened where they are: files in any library (the standard folder's, one kept in the list, the one shown), except
  those in Downloads; what is opened inside the app (the library, Recent, links, the last session's tabs); a file that
  cannot be copied (a message says so, as changes then go into it).
- Copying runs in the background; the tab comes when it is done.
- **Android** has no such setting: files of other apps always come as copies, into `Opened/` of the library shown
  ([android.md](../development/android.md)).

Code: `qt/src/app/AppOpenedCopies.cpp` (`AppController::openGiven`, `openQuestion`), `OpenedFileDialogs.qml`. Tests:
`LibraryFilesTest.aFileOpenedFromOutsideIsCopiedWhenTheSettingIsOn`, `OpenedFilesTest`.

### Changed by another program
An open document whose files another program changes (a sync app bringing a newer version, Xournal++, a PDF viewer
that saves annotations) is handled as a Markdown file is ([md-editor.md](md-editor.md), "Changed by another
program"): the files are watched, and looked at again when the window becomes active and after each save.
- Which files: the document's file (the `.xopp`, the PDF with notes, the PDF it annotates while it has no `.xopp`)
  and the PDF a `.xopp` annotates (not the app's copies in its cache). `DocumentSession::filesOnDisk`.
- Changed means: size or time differ from what the app read or wrote last, and so does the content (the size, or a
  sample of the first and last 64 KB); a file only touched is no change. The app's own writes are recorded when a
  save finishes (the `.xopp` renamed over the old one, a PDF with notes written anew or appended to, the merged PDF of
  pasted pages), and nothing is looked at while a save runs, so they never count. (`filesChangedOnDisk`, `stampFiles`.)
- Without unsaved changes, the document is read again at once, in its tab, at its page, and a note says so. With
  unsaved changes the window asks: **Reload** (the other version; the changes here are discarded) or **Keep mine**
  (not asked again about that version; saving writes over it). A reference split beside the tab closes when it is
  read again.

Code: `AppController::checkTextFiles`, `checkDocumentFiles`, `reloadDocument` (`qt/src/app/AppTextFiles.cpp`).

## The library cache (`.xournal_library/`)
Why it is built this way: [ADR 0004](../decisions/0004-library-index.md).

The cache only speeds things up and can be deleted at any time. Each folder with documents has its own hidden
`.xournal_library/`, with the cache of **only the documents directly in it** (never those of its subfolders). A
folder without documents gets none, and when its last document goes, the folder goes too (unless something other
than the app's files is in it). Opening a library reads the caches of all its folders and merges them; a subfolder
opened as a library of its own finds its caches already there. Entries are keyed by file name, so a folder moved or
renamed by any program keeps its cache. A `.gitignore` in it (`*`) keeps it out of git, whatever git program is used; only
a cache folder that was committed before needs a `git rm -r --cached`.

**Where the cache is kept** is a setting of each library (Settings → Storage), stored next to the library's other
state in `~/.config/xournal-qt/libraries/<key of the library>/library.json`:
- in the folders (the default on the desktop): the hidden `.xournal_library/` in each folder;
- in the app cache (recommended for folders that sync clients upload; **the default on Android**, where libraries
  are usually folders that Syncthing, FolderSync and the like keep in sync): the same cache folders under
  `~/.cache/xournal-qt/libraries/<key of the library>/<folder in the library>/.xournal_library/` (on Android the app's
  own cache, `/data/user/0/org.xournalqt.app/cache/xournal-qt/libraries/…`), so the library's folders get no files of
  the app. Documents moved by another program are found again by size and time (see the search index below).
  (A subfolder opened as a library of its own has its own setting and cache there.)

A library without a setting follows the platform's default (`Library::defaultCacheMode`). One that has cache folders
of its own when it is opened where the default is the app cache (a library made on the desktop, then synced to the
phone) gets them moved into the app cache once, and the setting is written; nothing is read again.

Switching moves the packs from one place to the other. Folders that cannot be written keep their cache in the app
cache in either mode.

**Clean-up** (Settings → Storage) shows what the cache of the library takes (bytes and files). "Remove all cache
folders of this library…" explains, then removes every `.xournal_library/` below the library (only the files the app
recognises as its own; a folder with other files in it stays) and the library's folder in the app cache, and closes
the window (asking about unsaved documents first), so the app does not build the cache again right away, e.g. while
the library is zipped to be sent. Until the library is opened again nothing is cached or indexed. The reading
positions are kept.

A cache folder holds a few **packs**, one file each, split by how often they change:
- `notes.pack`: per document (by file name): its kind (`xopp`, `pdf`, `md`, `image`; a PDF also what it is,
  `pdfKind`, see "Kinds of PDFs"), name, the size and time of
  its `.xopp` (a Markdown file, an image alone: of that file), the PDF it uses (relative to the folder when it is in
  the library; next to it: its name) with that PDF's size and time, and per page which PDF page it shows, the text
  of its text elements and its shape, and a sample of its own file (a hash of the size and of the first and last
  64 KB) that tells two files with the same size and time apart. Small; written again when a `.xopp` in the folder
  is saved.
  - A Markdown file has no pages: its entry has the text of its passages (headings, paragraphs, list items, table
    rows, code blocks), read through md4c without the Markdown syntax, which of them are headings (a hit shows the
    headings above it), and the targets of its links and `[[wiki links]]` (for backlinks later). Reading it is cheap
    (plain text, no PDF step); of a file over 2 MB only the start is read (cut at a line end), as it opens.
  - An image has no text: its entry has its name only.
  - A text or code file (kind `text`, only while the library shows text files) has its text, simplified like the
    rest, if the file is at most 1 MB; a bigger one has its name only. A hit shows the text around it on the card
    (no snippet cards). Other files are not in the index: the search finds them by name when they are shown.
- `pdf-text.pack`: per document, the text of the PDF pages it shows, tied to the PDF's size and time. Big; written
  only when a PDF changed or a document came or went. A document with over 1 MB of PDF text gets a file of its own,
  `pdf-text-<hash>.pack`, written only when that text changes.
- `previews.pack`: the covers (PNG, 360 px wide, drawn like the page thumbnails, of the title page; a
  Markdown file: its first page as it opens, an image: the image scaled down and turned upright by its orientation tag),
  each with the size and time of the document's files and its title page, so a changed document gets a new
  cover. A document saved again is drawn again and compared with its stored cover (the PNG, else the pixels):
  when it looks the same (a later page was edited), `previews.pack` is not written (0.3–0.6 MB that a sync client
  would upload on every save); the new stamp goes into `preview-stamps.pack` instead, a few bytes per document
  (its new stamp and the one in `previews.pack` it was compared with; ignored when that does not match). The next
  time `previews.pack` is written for any reason, it takes the new stamps and `preview-stamps.pack` is removed.
  (Not kept in `notes.pack`: a cover is drawn when its card is shown, often long after the index wrote
  `notes.pack`, which would then be written twice, and the index would depend on the covers.)
  Not compressed again (PNG is). A folder's pack is read when its first card is shown and kept in memory
  (up to 48 MB of covers; the folders used least recently go first); new covers are written a few seconds
  later. Renamed or moved in the app, a document takes its cover along. Covers of documents outside a library
  (recent files) are PNG files in `~/.cache/xournal-qt/previews`. What the words cover, sketch, thumbnail and
  stand-in mean, and the memory and workers of these pictures: [image-caches.md](../architecture/image-caches.md).

A pack is CBOR (Qt's `QCborValue`) compressed with zlib, behind a header with a format number: a pack of another
format is read anew. It is always written whole, under another name first (`QSaveFile`), never changed in place:
sync clients upload whole files anyway, and neither the app nor a sync client ever sees half a file. Changed packs
are written in the background a few seconds after the last change (at the latest 30 s after the first one), and
when the library is closed.

**Entries that survive a copy.** Each `notes.pack` entry also keeps a content hash (BLAKE2b-256) of its own file
(`sha`: the `.xopp`, the Markdown file, the lone PDF or image) and of the PDF it uses (`pdfSha`). They are computed in
the background after the documents are indexed (`LibraryIndex::fillHashes`; a document saved in the app gets its hash
at the next update). When a document has an entry whose file has the same name and size but **another time** (a library
copied by hand, unzipped by any app, synced by an app that does not keep times), the file's hash is computed and
compared: the same content takes the entry over with the new stamps (`LibraryIndex::adopt`), and its handwriting
(`InkTextStore::restamp`) and its stored cover (`DocumentCovers::adopt`) follow; nothing is read again and nothing is
recognised again. Never on name and size alone: another content (the same size) is read as usual. A preview asked for
before the index got to its folder is drawn again (and found to look the same: only the small stamps pack is
written). Measured hash speed on the development machine: about 700 MB/s (BLAKE2b; SHA-256 was 140 MB/s in Qt's
implementation, which is why it is not used).

**Reading positions are not cache.** The title page and the page each document was left at (and when it was last
read) are kept in the config folder, `~/.config/xournal-qt/libraries/<key of the library>/pages.json`, by the
document's path in the library: renaming and moving in the app take them along, and removing the cache folders
keeps them. Documents outside a library keep theirs in `~/.config/xournal-qt/documents/pages.json`, by their whole
path. (A library folder moved or renamed outside the app gets another key and starts without them.)

**The search index** is what the library search searches. A background thread keeps it up to date, one document at
a time:
- nothing changed (the `.xopp` and the PDF it uses have their size and time): nothing is read;
- only the `.xopp` changed (annotations, text elements, pages added or moved): the `.xopp` is read again, the PDF
  text is kept (only PDF pages not shown before are read) — e.g. 100 ms instead of 470 ms for a 300-page PDF; only
  the `notes.pack` of its folder is written;
- the PDF changed (also an attached one, or one elsewhere): its text is read again;
- renamed or moved in the app (also whole folders): the entries move along; only a pair's `.xopp`, which is written
  again with the new path of its PDF, is read again (without PDF text). A moved folder takes its cache folders
  along;
- moved or renamed by another program: a folder keeps its cache; a document without an entry takes over the entry
  of a file that is gone (in any folder) whose own file has the same size and time (a `.xopp`, a Markdown file, an
  image, a text file; a PDF alone: the PDF) and the same sample (of those, the one with the same name first): nothing
  is read, whatever it is called now. If the PDF it uses changed, only that is
  read again. Otherwise a renamed `.xopp` takes over the PDF text of an entry of the same PDF (same size and time),
  only the `.xopp` is read. So the order does not matter when the library looks at a folder before the app has told
  the index about a move it made (the file system watcher) — the move then finds nothing left to do;
- a document that is moved while the index is looking at it (found on disk, then gone): its entry stays as it was,
  for the move;
- a document that is gone: its entry is removed;
- packs of another format (`LibraryIndex::FORMAT`, an earlier pre-release's cache): not read; every document is
  read once and the packs are written over. Nothing of an older cache is converted.

Unsaved changes of open documents are not in the index (it reads the files). A document saved in the app hands its
entry over (made from the document in memory and the PDF text its search knows), so the index does not read the
saved `.xopp` again.

The snippet cards of Markdown files are drawn on demand as well (`MdSnippets.*`, image provider
`image://mdsnippet`): the file is read and parsed as the index reads it (the last 8 files stay parsed), the passage
alone is laid out (`md::snippet`, `qt/src/markdown/MdPassages.*`), and the hits are found in its text with the
index's matcher and marked where their source is drawn (`md::sourceRects`), so the card and the count agree.

The pages with hits of the extended search are drawn on demand (`HitPages.*`): the last 12 documents used stay
loaded, drawn pages stay in memory (up to 128 MB) without marks, and the marks are painted into the page image.
Measured on a 300-page text PDF: 3–13 ms per page (13 ms with ~700 marks of a one-letter search), 1–2 ms when only
the search changed.

Code: `qt/src/shell/Library.*` (library), `LibraryIndex*` (search index), `FileStamps.*`, `DocumentCovers.*`, `LibraryModel.*`, `RecentFiles.*`.

## Sharing a folder or the library

**Share folder…** (a folder card's menu, and "Share this folder…" in the library menu while a folder is open) and
**Share library…** (the library menu, the library's name at the top of its sidebar) put the folder with its subfolders, or the whole
library, into one zip (`qt/src/shell/LibraryShare.*`, the dialog `ShareZipDialog.qml`). The zip has one top folder
named like the folder (or the library), so any unzip makes one folder; the user's files are never changed.

| Format | What is in it |
| --- | --- |
| For xournal-qt (the default) | the documents as they are (a `.xopp` with its PDF, PDFs with notes, Markdown with its `name.assets/`, images, text and other files, sync conflict copies), with the library's readings of exactly these documents |
| For Xournal++ | notes as `.xopp` with their PDF; a PDF with notes becomes `name.xopp` + `name.xopp.bg.pdf` (as "For Xournal++" exports it), its recordings in `name.audio/`; a README |
| Plain PDFs | every notes document (a `.xopp`, a PDF with notes) as a PDF with the ink drawn into its pages (upstream's PDF export); the rest as it is; a README |

The dialog's choices (and their defaults):
- **Handwriting readings and covers** (on; xournal-qt format): the zip's folders get `.xournal_library/` packs
  written fresh for the shared documents only: `notes.pack` (their notes, text elements, Markdown passages, bookmarks,
  to-dos, tags, links, with the content hashes), `ink-text.pack` (the handwriting read), `previews.pack` (their card
  pictures, when the title page is the first page). Each entry is taken from the library's cache only when it is up to
  date with the file as it is now (`LibraryIndex::snapshot`, `DocumentCovers::storedEntry`), and it is stamped for the
  file as it is in the zip: its size and its time in whole seconds, which is the time the receiving app gives the
  unpacked file. Entries of other documents, stale entries, autosaves, clean copies and other caches never go along.
  A protected PDF has no readings (the library does not read it).
  - **PDF text too** (off: "faster search, bigger file"): `pdf-text.pack` as well. Without it, the recipient's library
    reads the PDF text of documents that show PDF pages (their handwriting and covers are kept).
- **Version history** (off): PDFs with notes that keep versions go as a copy written anew in one piece, without them
  (as Share sends one: `HybridPdf::compact`), as do PDFs with notes saved incrementally (older revisions may hold
  deleted ink). On: they go as they are.
- **Recordings** (on; their number and size are counted when the dialog opens, `LibraryShare::survey`): a `.xopp`'s
  recordings go into `name.audio/` next to it (where the app finds them by name, [audio.md](audio.md)); a PDF with
  notes carries them. Off: they stay behind, also the recordings a PDF with notes carries (left out of its copy) and
  files already in a `name.audio/` folder next to their notes.
- **A password** (off; only where the libzip in use can write AES, `Zip::aesAvailable()`: not in the Android build,
  whose vcpkg libzip has no crypto backend): every entry encrypted with WinZip AES-256. The dialog says that Windows
  Explorer and macOS Finder cannot open such zips; 7-Zip and Keka can.

**Protected PDFs** go as they are, encrypted with their password (the summary lists them). **Files outside the
folder** that documents need (a `.xopp`'s PDF or background picture by path, a Markdown file's picture) go into
`_attached/` in the zip, and the copies' paths are rewritten (a `.xopp`'s `filename` attributes, relative; a Markdown
link through `LinkRewrite::rewriteMarkdown`); a `.xopp` that names a file inside the folder by an absolute path gets
a relative one. **Links to documents outside the folder** (Markdown links; the links of notes as the library index
knows them) are listed in the summary; links between shared documents stay as they are (relative).

Every entry carries its time twice: as the DOS time every unzipper reads and as the extended timestamp field (0x5455,
UTC seconds) that Info-ZIP, 7-Zip, macOS and this app read. The top folder's `.xournal_library/share-manifest.pack`
lists every file with its size, content hash and time, the app's version and the choices (the receiving app reads it
and does not keep it). Files that are compressed already (PDFs, `.xopp`, pictures, recordings, the packs) are stored,
the rest deflated.

It runs on a worker at low priority with a progress dialog ("Writing the zip…", Cancel) and ends with a summary: the
zip's name and size, how many documents went with their readings, the attached files, the links outside, the
protected PDFs, what was left out, and **Show in file manager** (the desktop; where the platform's share sheet works
later, there) and **Save a copy…** (a folder dialog). The zip is written into the app cache (`share/<name>.zip`, the
folder Share's copies use) through a temporary file that libzip renames at the end, so a cancelled or failed zip
leaves nothing; zips there older than a day are removed when the next one is written (the folder's owner is
LibraryShare). Tests: `LibraryShareTest` (shell), `InkLibraryTest.aSharedZipUnpackedWithOtherTimesIsNotReadAgain`
(hwr), `HomeScreenTest.shareLibraryAsZipAndOpenItInTheLibrary` (ui).

### Receiving a shared zip

A `.zip` opened with the app (the file manager's "Open with", the open dialog's "Shared folders (*.zip)", dropped on
the library) asks **Open in library** (`OpenZipDialog.qml`, `qt/src/shell/LibraryUnzip.*`): it says what the zip holds
(and whether it carries the library's readings), and unpacks it into a new folder (the zip's top folder, else named
after the zip; " (2)" when the name is taken) inside the folder chosen, **Inbox** by default. A zip with a password asks
for it (a wrong one says so); an AES zip where libzip cannot read AES says to unpack it with another app.
- Everything goes into a hidden folder next to the target first and is renamed into place at the end: the library
  never sees half a folder; cancelled or failed, nothing stays.
- No path leaves the target: names with `..`, absolute paths, drive letters and Windows streams are left out (listed),
  as are symbolic links and duplicates. At most 200,000 entries and 64 GB, and the zip must fit the free space; each
  entry is checked against its stated size while it is written.
- The files get the times the zip gives (UTC), so the readings it carries match them; the packs go where the library
  keeps its cache (in the folders, or in the app cache under the new folders' paths, before they exist). The library
  then shows the new folder and reads nothing again. Unpacked by another app (Explorer gives local DOS times,
  two-second steps), the library adopts the entries by size and content hash (above, "Entries that survive a copy").

## Search in an open document
The search of an open document (Ctrl+F, and the tab overview's search over all open documents) works on a text index
of the document (`qt/src/session/DocumentTextIndex.*`), kept while the document is open:
- the PDF text per PDF page, simplified like the library index's. On opening it is taken from the library index when
  that read this PDF as it is now (same size and time): the search has all counts at once. Otherwise it is read once
  in the background (2 s after opening, or at the first search), from the current page outwards, only while the
  canvas has no page in view to render, with a poppler instance of its own (the canvas never waits for it);
- per page the text its text elements show (visible layers; Markdown boxes as drawn), from the document in memory:
  unsaved edits, undo and redo are searched; a changed page is read again once the edits pause, pages that come, go
  or move take their text along.

The search bar (Ctrl+F) has the **Fuzzy** toggle of the library (below, "Fuzzy search"): on, the text typed is read
with the fuzzy search's syntax, typos tolerated.

A search has two steps (`DocumentSearch.*`): a string scan over the index counts the hits of every page (about 7 ms
for the 1,300 pages of the pgf manual, on each key typed) - the count, "n pages with hits", the marks in the sidebar
and the page grid and the counts in the tab overview come from it at once. Where the hits are drawn is computed
only for the pages shown (canvas, thumbnails in view, the first pages of the overview) and the page of the current
hit, from the text and the box of each character that poppler gives for the page (read on demand before any other
work; the last 48 pages are kept). Fuzzy terms (the fuzzy search, below) are counted from the words of each page (its vocabulary), not by a scan.
Both steps match the same text with the same matcher (`TextMatch.*`:
case-insensitive, whitespace runs as one space - so a phrase across a line break is found -, ligatures as their
letters, a word broken at a line end with a hyphen found whole), so the count and the marks agree.

Nothing searches on the UI thread: on a 1,321-page manual the counts of a document in a library are there in about
10 ms, a document read for the first time has all counts after a few seconds in the background (the first hits after
0.1 s), and each key typed costs a few ms. The index takes about 6.6 MB for that manual's text, the kept character
boxes about 4 MB, the worker's poppler instance about 8 MB.

## Fuzzy search
"Fuzzy" in the library's search field (and in the tab overview's and an open document's search bar, below) turns on
fzf's extended search syntax
(modelled on [fzf](https://github.com/junegunn/fzf#search-syntax); its matching is ported from fzf, MIT). Off by
default; an app-wide setting (`fuzzySearch` in the `xournalQt` part of the settings file), shared by all windows. Off,
the search is exactly the plain one. The button's tooltip is one line; a **long press or a right click** on it (in
the library, the tab overview and a document's search bar) opens the **help** (`qt/src/app/qml/FuzzyHelp.qml`, also from Settings →
Search): what fuzzy means for names and for text, with the typo tolerance as it is set, the syntax with an example
per row, and how the pages with hits are chosen. The help is where this text lives; the table below mirrors it.

**Settings → Search** has the same switch (the same setting: turning it on there turns the button on, and back) and
the **typo tolerance** of fuzzy terms in text (`fuzzyTypos` in the `xournalQt` part of the settings file): *Off*;
*1 letter, in words of 5+ letters* (the default); *up to 2 letters, in words of 8+ letters* (terms of 5-7 letters
still one). A query takes the tolerance when it is parsed, so a changed setting counts from the next key typed.

| Typed | Finds | Example |
| --- | --- | --- |
| `tbine` | names (and folder paths) with these letters in this order, best first; in text: words with the letters close together from their first letter on, or with a typo | `tbine` finds "turbine", `klmn` "Kalman" |
| `a b` | both (a space is AND), anywhere in the document | `kalman filter` |
| `a \| b` | either; `\|` binds closer than the space: `a b \| c` is a and (b or c), as in fzf | `lecture \| exercise` |
| `!a` | without it: not in the name, the folder path or the text (an exact substring; `!'dft`: fuzzy) | `kalman !draft` |
| `( … )` | a group, also negated: `!(a b)` (parentheses are an addition to fzf's syntax) | `(lecture \| exercise) !draft` |
| `'a` | exactly these letters, also in names (no fuzzy words) | `'turbine`: not "turbnie" |
| `'a'` | the whole word | `'wind'`: not "window" |
| `^a` | the name starts with it; in text: a word | `^intro`: "Introduction" |
| `a$` | the name ends with it; in text: a word | `sheet$`: "Exercise sheet" |
| `^a$` | the name is it; in text: the whole word | `^lecture\ 3$` |
| `tag:a` | documents with the tag `#a` (typed in them, or a keyword of the PDF), also the tags inside it; `tag:a/` only those inside it ([tags.md](tags.md)); also in the plain search | `tag:course` finds `#course`, `#course/math`; `kalman !tag:draft` |
| `\ ` `\(` `\)` | a space, a parenthesis within a term | `kalman\ filter`: the phrase |

Case never matters. A term left empty by its marks (`^`, `!`) is ignored, as fzf ignores it. An expression that is
not valid (a `(` not closed, a `)` not opened, a `|` without a term on both sides, empty `()`) is never an error: a
short red hint next to the field says why, and the text is searched as plain text.

**What is matched where.** A document's **name** and its **folder path** in the library are matched with fzf's
algorithm (FuzzyMatchV2 and its exact, boundary, prefix, suffix and equal matches) and scored: the name first; a term
not in the name is looked for in "folder/name" (so `uni lect` finds `Uni/Lecture 3`) and scores a quarter. Its
**text** (PDF text, text elements, Markdown passages, text files) is read with the same matcher as the plain search
(`TextMatch`: case, whitespace, ligatures, hyphenation):
- a **plain term of 3 or more letters and digits** (`tbine`) matches **word by word** (`qt/src/session/WordMatch.*`):
  a word matches when
  1. it contains the term (what the plain search finds in it: "turbine", "turbines" for `turbine`) - *exact*;
  2. it starts with the term's first letter and has all its letters in this order, with at most half as many other
     letters between them as the term has (rounded down; letters after the last one do not count): `tbine` finds
     "turbine" (u, r between) but not "tambourine" (5 between), `klmn` "kalman", `thrm` "thermal", `mtrx` "matrix",
     `abc` "abacus" but not "abduct" - *fuzzy*;
  3. it is the term with a **typo**, if the term has 5 or more letters: one letter swapped with the next, left out,
     added or wrong (`turbnie`, `trbine`, `turbinne`, `turbime` find "turbine"; Damerau-Levenshtein distance, optimal
     string alignment) - *fuzzy*. How many typos is a setting (Settings → Search, above).

  The hit is the whole word (a word broken at a line end is one word), in the count and in the marks. fzf's score was
  tried as the threshold for rule 2 first; on a dictionary of 73,000 words it does not tell good matches from bad
  ones (turbine 77 % of a perfect score, tambourine 71 %; kalman 72 %, klansman 75 %), the letters in between do. A
  fuzzy subsequence over the whole text would match nearly anything; within one word it does not. The first letter
  at the word's start keeps short terms from matching letters scattered through long words;
- a **term of 1-2 letters** (`tb`), or one with other characters (`e.g`, `c++`, `a\ b`), stays a substring, as in
  the plain search;
- `'exact` is a substring, `'word'` the whole word, `^pre` / `end$` a word that starts / ends with it, `!term` a
  substring that must not be there (`!'term` is fuzzy, also in text).

A term **holds for a document** when its name/path or its text
has it, and the document is found when the expression holds with these values: `kalman filter` finds a lecture with
"Kalman" on page 3 and "filter" on page 7, and `lecture !draft` drops "Lecture 3 draft" and every document with
"draft" in it. Folders are found by their names and paths, other files (not indexed) by their names only.

**Pages with hits** (the extended search): the pages with hits of the terms that are not negated on which the
expression holds, a term counting as found on a page when that page, the name or the folder path has it. So
`kalman filter` lists the pages that have both words, and `lecture kalman` (with "Lecture" in the name) every page
with "kalman". When the expression holds on no single page (the words are on different pages), all pages with hits
are listed, so a document found never shows an empty row. A Markdown file's passages are its pages here. The count
on a card is all hits of the terms that are not negated (overlapping hits of two terms count once, as they are
marked).

**Order**: fzf's score of the name and folder path first (documents found only by their text have none), then
documents with exact hits in the text (a word that contains the term, or a hit of a term that is not fuzzy) before
those whose words only match fuzzily, then the hits in the text, then the newest. The matched letters of a name are highlighted on its card, as fzf shows them.

Opening a hit (a card, a page, a snippet card) searches the document with the same query and syntax; its search bar
shows Fuzzy on, and refined there it stays a fuzzy search until the bar is cleared. The pictures of the pages mark every term
that is not negated where the search of an open document marks it: the page's PDF text is read with the boxes of its
characters (a poppler instance of the cached document, `PdfLayoutReader`) and matched with `TextMatch`, so `^`, `$`
and `'word'` are marked at word bounds and a fuzzy term's words whole. (The plain search's pictures still use
poppler's search.)

**Vocabularies.** Matching every word of megabytes of text for each key typed would be slow, so fuzzy terms are
matched against the distinct words instead (`qt/src/session/Vocabulary.*`): every word seen gets a number in one
dictionary for the program (never forgotten; a few MB at most), each page (a Markdown file: each passage) gets its
words with how often each occurs, made from the index text in memory (the packs do not change) when the fuzzy search
is turned on or at its first search, and kept until the document changes, and a term is matched once against the
dictionary (the last 16 terms are kept). A page's count is the sum of the counts of its matching words, the hits
`TextMatch` marks in its text; where a substring term's hit overlaps a matching word, that page is counted in its
text, so it counts once, as it is marked. The index of an open document does the same per page. With the fuzzy
search on, it makes the vocabularies of its PDF text on its worker (the one that reads the text, at idle priority)
as soon as the text is known - when it is read, when the setting is turned on - so the first fuzzy search finds them
made; otherwise the first fuzzy search makes the missing ones on the UI thread (still so for a fuzzy search handed
over from the library while the document opens: it comes before the worker had a turn).

**In an open document** the search bar (Ctrl+F) has the same button. It is one setting, not one of its own: a tap
turns the app-wide setting on or off (the library's and the tab overview's buttons follow) and searches the text in
the field again in that mode. What the button shows is the mode of the document's search while there is one - so a
search handed over from the library or the tab overview with Fuzzy on shows it on, even when the setting is turned
off elsewhere meanwhile - and the setting when the bar is empty; a new search takes the setting, a search refined in
the bar keeps its mode. The count, "n pages with hits", the page grid and the marks in the sidebar are the fuzzy
search's (every hit of a term that is not negated; its whole word marked), and an expression that is not valid is
searched as plain text with a short red hint in the bar, as in the library. The reference view has no search bar of
its own.

**The tab overview** ("search all documents", Ctrl+Shift+F) has the same button and setting: a document (its
title, and the text of its search index) is marked when the expression holds, its title's matched letters are
highlighted, a card found only by its title says "In the name", one whose hits the expression excludes "No match",
and its row of pages (the extended view) lists the pages on which the expression holds, as in the library. "Names"
there with the toggle on: the expression over the titles alone.

The query is parsed once per search (`qt/src/session/FuzzyQuery.*`, fzf's port in `FuzzyMatch.*`), each text is
scanned once per term that is not fuzzy; fuzzy terms are counted from the vocabularies of words (one per document,
made in the background once the fuzzy search is on; an open document's too). Typing waits 300 ms before it searches.
On a generated library of 3,000 Markdown files (~12 MB of text) a search takes tens of milliseconds, up to about
200 ms for a long query with groups; in an open 1,321-page document a few ms per key. The benchmarks:
`XQT_BENCH_FUZZY=3000 xqt-shell-tests --gtest_filter='LibraryFuzzyTest.bench*'` (the library) and
`XQT_BENCH_PDF=<pdf> xqt-session-tests --gtest_filter='DocumentSearchTest.bench*'` (an open document).

## Home screen
- It is the first tab (library icon and name). It is shown when no document is open, and closing the last tab
  returns to it. Ctrl+Shift+L toggles it. Ctrl+Tab goes back to the document.
- **Library**:
  - views: folders with breadcrumbs, or all documents at once; sort by name or last modified
  - **The new tile** (`NewTile.qml`): the first free cell after the last card (a GridView has no cell of its own for
    it: the grid's footer puts it into the last row, or starts a row). **Note**: a document of notes in this folder,
    named "Untitled" (a name free for every kind of document: "Untitled (2)" and so on), the paper of last time (in the
    PDF files mode a PDF with notes); **Text · PDF**: Markdown text kept in a PDF with notes (room for ink, one file)
    and **Markdown · .md**: a plain Markdown file there, side by side, whatever Settings → Documents says;
    **Paper & template…**: the new document dialog; **Import files…**, **Import a folder…**, and a line saying files
    and folders can be dropped. It is the same as "+" (the same functions), in the place where the next document goes.
    Not while searching, filtering (favourites, a tag) or selecting. An empty folder shows only the tile (its message
    and three buttons are gone). The tab overview has the tile after its last tab (Note, Text · PDF, Markdown · .md, Paper & template;
    it closes the overview), in place of its header's "new document".
  - **Show** (the button next to the sort button; in a narrower window and on a phone View → Kinds of files shown,
    see [adaptive-layout.md](adaptive-layout.md), "The home screen and the tab overview"): which kinds of files the
    library shows. A setting of each library,
    kept in its `library.json` (`"show"`), for "Folders" in the sidebar ("Files" there shows everything). It applies to the grid, the flat list, the counts on folder cards and the
    search results (the Recent grid is not filtered: it lists what was opened, from any library).

    | Toggle | Default |
    | --- | --- |
    | Notes (`.xopp`, `.xoj` alone) | on |
    | PDFs (alone or with their `.xopp`), and "only PDFs with notes" (with a `.xopp` next to them, or hybrid PDFs) | on, off |
    | … "only PDF text documents" | off |
    | Markdown (`.md`) | on |
    | Images (alone or with their `.xopp`) | on |
    | Text and code | off |
    | All other files | off |

    A PDF with its `.xopp` counts as a PDF, an image with its `.xopp` as an image. "Only PDFs with notes" and "only
    PDF text documents" take what a PDF is from the index ("Kinds of PDFs"): no PDF is looked into on the UI thread.
    A PDF the index has not read yet counts as a plain one until it has (the grid lists again as the index finds out
    more, at most twice a second). Both on: the text documents. Turning text files on or off brings them into
    the search index or takes them out.
  - search: folders whose name matches (tap one to open it), then documents whose name or text matches; "Fuzzy"
    in the field: fzf's syntax, names ranked (see Fuzzy search above)
  - extended search (the pages button next to the search field): each result also shows its pages with hits,
    marked, in a row under the title (swipe or scroll sideways); tapping a page opens the document at that page
    with the search active. A Markdown file shows a row of **snippet cards** instead: per passage with hits (a
    paragraph, a list item, a table row under its header, a code block) the passage drawn by our Markdown renderer,
    the headings above it on top (*Lecture 3 › Kalman filter › Prediction*), the hits marked like on the pages (the
    first one, which opening the card makes current, in orange), a long passage cut to a few lines around its
    first hit. Tapping a card opens the file at that passage with the search active. The cells are taller; − / + (also Ctrl+wheel, pinch) make them smaller or bigger, in
    both views. Texts shorter than 4 characters are searched on Enter.
  - New (the file with a plus): "New document…" (name, background, paper size: A0 to A7, Letter, Legal, 16:9, or the size set
    in Xournal++; orientation; it is saved at once in
    the current folder), "New Markdown file…" and "New text file…" (an empty `name.md` / `name.txt` there, opened to
    write in: [md-editor.md](md-editor.md)).
  - Quick note (the lightning): a new note in the library's `Inbox/` named by the date and time, opened at once; or a
    line in today's `Inbox/<date>.md` (a setting). Also Ctrl+Alt+N, ⋮ → Document in a document and `xournal-qt --quick-note`
    ([quick-note.md](quick-note.md)).
  - Import: files, or a folder with all its subfolders (the Import button's menu); also dropping files or folders
    from the file manager. They are copied. Its word "Import" stands beside the icon where the header has room for
    the words (`home.roomy`): testers did not read the tray with an arrow alone (xournalpp/xournalpp#7770).
  - New folder
  - In a window too narrow for all these buttons (and on a phone, where it floats at the bottom right) they are one
    button, **"+"**: Quick note, New document…, New Markdown file…, New text file…, Import files…, Import a folder…, New folder…
    (on Recent: Open a file…); the ways to show the cards (All documents at once, Kinds of files shown, Sort, Last
    page, the size of the cards) are in **View**; Favourites is the star of the switch at every size
    ([adaptive-layout.md](adaptive-layout.md), "The home screen and the tab overview").
- **Recent**: the documents opened lately that still exist (the list is shared by all windows:
  `recent.json` in the config folder), and the folders opened as a library that are not in
  `<Documents>/Xournal_Libraries` ("Open a folder as library…", `xournal-qt <folder>`, the file manager's action),
  mixed with the documents by when they were opened (`"library": true` in the list). A library's card is a folder
  with a library mark, its name and path; a tap opens it in a window of its own like "Open a folder as library…" (a
  window of that library that is open already comes to the front; this window's own library: its home screen). Its
  menu has Open library, Show in file manager and Remove from this list; it is never selected, renamed, moved or
  trashed from here. A folder that is gone drops out. The "Show" filter does not apply to the Recent grid.
- **On a card**:
  - tap: open (a folder: enter it; another file (not a document or text): its app, below)
  - a folder's menu: "Share folder…" (a zip, see "Sharing a folder or the library"); "Open as library (new window)"
    opens that folder as a library of its own, in another window
    (another process, as "Open a folder as library…"). Its documents' caches are already in its folders
    (`.xournal_library/`), so nothing is indexed again. (Not so when the library keeps its cache in the app cache:
    the subfolder is a library with a key and settings of its own, starts with the cache in its folders and indexes
    its documents once.)
  - on the title (name and the line below it): press and hold, or a double click with the mouse, renames it in place
    (above, "Renaming"); a click there opens it a moment later, a right click opens the menu
  - press and hold (finger or mouse, 450 ms): **selects it** at once, while still held, and starts selecting (as a
    phone's file manager; held on others, they join; held on a selected one, it stays selected and can be dragged). A library's card in Recent cannot be selected: held, its menu opens
  - right click or ⋮: the menu (Open, Select, Rename, Copy to…, Move to…, Show in its folder,
    Open externally (Markdown, text and other files, images: [md-editor.md](md-editor.md)), Share… (see
    hybrid-pdf.md; a text file: the file itself), Show in file manager, Remove from list, Move to trash)
- **From a tab**: its menu (right click, a finger held on it) has **Show in library** for a file in this window's
  library (the home screen opens on the file's folder, the search cleared, its card current and in view:
  `HomeView.showFile`) and **Show in file manager** (where the system has one: not on Android).
- **Other files** (Office files and the rest, shown with "All other files"): a card with an icon of their type (a
  document, spreadsheet, slides, archive, audio, video or image file, by extension and MIME type; else a plain file),
  the extension as badge, the whole file name, size and date. A tap opens it with the app the system has for it
  (`QDesktopServices::openUrl`: `xdg-open` on Linux, an intent on Android); no tab opens and it is not in Recent. A
  text file's badge is its extension too ("PY", "TEX"; "TXT" without one), with its first lines as preview.
- **Show in file manager** selects the file in the file manager: `org.freedesktop.FileManager1.ShowItems` over D-Bus
  on Linux (when no file manager answers there, or Qt has no D-Bus: the folder is opened), `explorer /select,` on
  Windows, `open -R` on macOS; a folder is opened. Not offered on Android. Everything handed to the system goes
  through `qt/src/shell/SystemApps.*`, which the tests replace with a fake.
  - press and hold, then move: drag onto a folder card or a breadcrumb to move it there
- **Selection**:
  - Ctrl+click toggles, Shift+click selects a range. The circle in a card's corner selects it; while something is
    selected, taps select too. Ctrl+A selects all, Esc clears the selection.
  - The bar at the top: Open, Copy to…, Move to…, (Remove from list), Trash.
  - Dragging a selected card moves the whole selection.

### The sidebar

At the left of the library: what the library holds besides the cards of one folder. The button at the start of the
header (`librarySidebarButton`) opens and closes it.

- **The library's name** with ▾: the menu of the libraries (another one, a new one, a folder as library, share, export).
- **Recent** with the number of documents, **Tags**, **To-dos** with the number of open ones: their pages (above, [tags.md](tags.md),
  [todos.md](todos.md)). While one is shown the header's switch names it, beside the library's tab, which leads back to
  the documents. The numbers are those of the whole library: the pages' own filters do not change them.
- **Memos**: the library's recordings ([audio.md](audio.md), "Memos"). To-dos and Memos have a **+** that writes or records
  a new one at once.
- **Stickers**: the library's folder of this name ([stickers.md](stickers.md)), there once the folder is; a tap opens it in the
  grid.
- **Folders | Files**, the switch above the tree: **Folders** lists the documents the library shows (its "Show" filter);
  **Files** lists every file in the folders, the ones that are not documents greyed a little. The grid, the flat list
  and the search show the same set. The choice is kept per library (`"files"` in `library.json`); the kinds chosen in
  Show are those of Folders: with Files they cannot be changed, and the menu says why. Files that belong to a document
  (its pictures, recordings, attached PDF), hidden files and backups are listed by neither. With Files, text files come
  into the search index as with Show's "Text and code".
- **The tree**: the library's folders and documents by name. A tap on a folder
  opens it in the grid and unfolds it; the arrow only folds and unfolds. A document opens as a tab, a file that is not
  a document with the system's app. The tree follows the grid: the folder shown there is marked and the folders above it
  are unfolded, also after a breadcrumb or a folder card.
- **Long names, deep folders**: a name takes up to three lines before it is cut at its end (the marked one six); a document's has no `.xopp` (as
  on the cards; with Files the whole file name). A folder is set in by 12 px a level (9 beside a document), from the sixth
  or seventh on no further. What is still cut shows whole, with the folders above it, while the mouse rests on it. A
  finger held on any row shows the same, and letting go then opens nothing. Recent, Tags, To-dos and the switch scroll
  away with the tree, so a low window has room for the folders; the library's name stays.
- **Where it is** ([adaptive-layout.md](adaptive-layout.md), "The library's sidebar"): beside the grid in a wide window
  as long as it is left open there; else, and on a phone, a drawer over the grid, closed at first, which closes once
  something was chosen.

**Beside a document** the page sidebar's first tab, **Library**, shows the same sidebar (`inDocument`). There a tap on a
folder only unfolds it and the page stays; **Open in library** at the folder's end (the library's icon with a ›) goes to the library tab at that
folder, a section to its page there. The open document is marked, and its folder unfolded once it is opened.

Recent, Tags, To-dos and the ▾ menu were in the header's switch until 0.13.1; they have this one place now.

`LibraryTreeModel` (`qt/src/shell/LibraryTree.h`) is the tree: only unfolded folders are read, and only while it is
shown. `LibraryCounts` has the numbers, from the library's index. `LibrarySidebar.qml` draws it, `LibraryDrawer.qml` puts
it beside the grid or over it, `PageSidebar.qml` beside a document; `LibraryMenu.qml` is the menu.

### Going to a document or a library

**Ctrl+P** (a shortcut like any other: Settings → Shortcuts, "Go to a document or library…"), or the first entry of the menu of
the libraries, opens one field over a list, in the middle of the window; on a phone a sheet from the bottom. In this order:

1. **Open**: the open documents, the one used last first and the one on the screen at the end, so Ctrl+P and Enter go
   back to the document before (on the home screen: to the one behind it);
2. **Recent**: the last eight, all of them once something is typed;
3. **In the libraries**: every document of every library, once something is typed (this window's library first);
4. **Libraries**: those of the menu, and folders opened as one before.

Typing filters by name and by folder ("mech 02", "mechanics/week"): every word must be in one of them. A name that
starts with it comes first, then a word that does, then the name, then the folder; with the library's **Fuzzy** search on
the expression is read as there. Up, Down, Page Up and Page Down choose, Enter goes there, Esc closes; a tap goes there
at once. A document opens as a tab of this window, also one of another library. A library is opened as from the menu:
this window's shows its home screen, another one a window of its own (Android: the window switches to it).

Each document is listed once. What the "Show" filter hides is found nevertheless; text files only where the library shows
them; files that are not documents never. The Downloads folder is a library to go to, but its files are listed only while
it is the library shown. At most 100 rows per group. A row has the name (two lines if need be) and below it the folder, cut
at its start: the last folders tell more than the first.

Print, which had Ctrl+P until 0.13.1, has **Ctrl+Shift+P**.

`QuickSwitchModel` (`qt/src/shell/QuickSwitch.h`) is the list, `AppQuickSwitch.cpp` fills it and goes to what was chosen,
`QuickSwitcher.qml` shows it. The libraries' folders are read by a background job each time it opens; what was found the
last time is listed until then (names and paths only, at most 50,000 documents, kept by the window).

### In the code

`HomeView.qml` holds the home screen's state (the page shown, the columns of the grids, the selection's helpers, the
card menu's target `menu*`) and lays out its parts, each a file of its own instantiated once there:
`HomeSelectionBar.qml` and `HomeSelectionActions.qml` (what to do with a selection: the row at the top, or the bar at
the bottom), `HomeHeader.qml` (the header's buttons and the slots the switch, the breadcrumbs and the search go into),
`LibrarySwitch.qml`, `LibraryDrawer.qml` (the sidebar), `LibraryCrumbs.qml`, `LibrarySearchField.qml`, `LibraryShowMenu.qml`, `LibrarySortMenu.qml`,
`LibraryGridPage.qml` and `RecentGridPage.qml` (the two grids), `MoveDragOverlay.qml`, `LibraryItemMenu.qml` (a card's
menu), and the dialogs in `LibraryDialogs.qml`, `LibraryArchive.qml` and `LibraryImport.qml`. The parts read the state
through `home` and one another by their ids (HomeView.qml's context); an id another part uses is an alias on its file's
root (`libraryPage.libraryGrid`, `libraryDialogs.renameDialog`).

## On the device

What only a real device, screen or another app can show; walked before a release from the [device checklist](../testing/device-checklist.md).

- [ ] Start with the settings and a library of an earlier pre-release (0.8.0): the app starts; the library reads its
      documents once (the progress shows), the second start reads nothing; tags, to-dos and bookmarks are there after
      that first read.
- [ ] The new tile on the Fold folded and unfolded: its links big enough for a finger, Note and Markdown at once.
- [ ] The library's sidebar with a finger: pulled in from the left edge (Android's own back gesture starts there too: a
      little further in, the drawer comes), let go half way, closed by a tap beside it and by Back; its rows big enough;
      a long name held shows whole above the finger, and scrolling the tree does not bring it up; the arrow at the edge of a
      document's sidebar dragged with a finger and with a pen; on a tablet held sideways it stays beside the cards.
- [ ] The quick switcher on a phone with its on-screen keyboard: the sheet stays above it, the list scrolls; with some
      thousand documents on a network drive or a memory card the first letters are not held up.
- [ ] On the Fold (folded, unfolded, sideways) and a desktop: the home screen's header, switch, breadcrumbs, search,
      grids, the floating "+", a card's menu and its dialogs (rename, move to, trash, import, archive); a card's menu,
      rename and trash act on that card, also on the Recent grid.
- [ ] "Copy files I open into the library" on (Linux, Windows, macOS): a PDF opened from the file manager, with the app
      closed and with it running, opens as the copy in `Imported/`; the same PDF again shows that copy with its notes.
