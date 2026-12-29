# Typst documents

[Typst](https://typst.app) files (`.typ`) are documents of the app: the source is written on the left, its pages are
seen on the right and follow the text. The packages for Linux, Windows, macOS and Android bring the Typst library
([releasing.md](../development/releasing.md#typst-the-rust-library)); a build of your own has it once
`qt/scripts/rust-build.sh` was run ([qt/rust/README.md](../../rust/README.md)). Without it a `.typ` is still opened,
written, saved and searched, and the window says that Typst is not available here, and why. `xournal-qt --typst-info`
prints whether the library was found and makes a sample document with it.

## Files
- **Opened** as any document: Open, the library, Recent, the command line, "Open with" in a file manager (the
  package's MIME type `text/x-typst`), dropped on the window. Also by a wiki or Markdown link to it.
- **A new one**: ＋ in the library → "New Typst document…". It starts empty, in its source.
- **In the library** each `.typ` is a card (TYP, with its first lines), found by its name and its text. "Show" → Typst (.typ)
  hides them.
- **Saved as plain text**, nothing else is ever written: the same bytes for what was not changed, the line ends and a
  BOM of the file kept, atomically (`TextFile`). Pages, places, errors and the PDF for the screen are the app's own (the
  PDF is in the app's cache, and gone when the tab closes).
- **Autosave, recovery after a crash, the question about unsaved changes, a change by another program** (read again
  if nothing was changed here, else asked) are those of every text file: [md-editor.md](md-editor.md), "Files".
- **Read only**: the window's read-only mode shows the pages alone. A file that cannot be written, or that is not UTF-8,
  can be read but not changed, and the window says so.

## Writing
The source has line numbers, colours for headings, marks, formulas, code, strings, comments, labels and references, the
line of the cursor tinted, and long lines wrapped. Text size, font, keys and the rest of what every source has:
[source-editor.md](source-editor.md).
- **Keys**: Tab and Shift+Tab indent (the selected lines; two spaces), Enter keeps the indent and goes on with a list's
  `-`, `+` (an empty item ends the list), Ctrl+B `*…*`, Ctrl+I `_…_`, Ctrl+/ a comment. Undo and redo: the window's keys
  and buttons, step by step; each open file has its own history until its tab closes.
- **The row above the text** has the same for a finger: a heading (`=`, again: a level deeper, then plain text), bold,
  italic, a list (`- `) and a numbered list (`+ `) (again: plain lines), a formula (`$…$`), a reference or citation (`@`,
  with the labels and keys to choose from), a picture as a figure, a table, code (`` `…` ``), a comment and the indent. On
  a phone it is right above the on-screen keyboard while that is open.
- **Find and replace** (Ctrl+F, Ctrl+H) work on the source, as for a `.md`: match case, whole words, regular expressions,
  "Replace all" as one step. The hits are marked in the pages too.

## Writing help
Typst's own `typst-ide` answers, in the app, over the last pages that were made, with the text as it is now (all of it
takes less than a millisecond in a thesis of 150 pages; each question may take at most 2 s, on a thread of its own).
- **Suggestions while typing**, after `#` and the name after it, after `@`, after `.` in code and after `(` and `, ` in a
  call (its parameters, also while its bracket is not closed yet), and with **Ctrl+Space** anywhere. Up and Down choose,
  Enter or Tab takes one, Escape or a click elsewhere closes them; a tap takes one. A function comes with its brackets and
  the first place to fill in selected. Those that begin with what was typed come first.
- **After `@`: the labels of the document and the keys of its bibliography** (`#bibliography("refs.bib")`), also in an
  included file.
- **What a thing is**: the mouse resting on it for a moment shows its description (a function's documentation, a value, a
  label's text).
- **Where it is defined**: F12 at the cursor or Ctrl+click: in the same file the cursor goes there, in another file of the
  document that file opens at its line. Typst's own functions have no file ("Defined in Typst itself").
- Go to a heading (Ctrl+Shift+O): the headings of all files of the document, and while searching its figures and labels
  ([navigation.md](navigation.md)).
- (Not yet: finding all uses, renaming, formatting. Tinymist, which VS Code uses, has them; it
  would come as a program of its own that the app talks to, in place of these questions, see "Decisions" 7.)

## Figures
- **The picture button** asks for a picture (PNG, JPEG, GIF, SVG, WebP, PDF). One from outside the document's folder is
  copied into its `figures` folder (another name if that one is taken: "-2"); one in the folder stays where it is. Written
  at the cursor, on a line of its own:
  ```typst
  #figure(
    image("/figures/photo.png", width: 80%),
    caption: [Caption],
  ) <fig:photo>
  ```
  with "Caption" selected. The path is from the document's folder, so it works in included files too; `@fig:photo`
  refers to it.
- **Paste (Ctrl+V)**: a copied picture (a screenshot, from a browser) is saved as `figures/pasted-<date>-<time>.png` and
  written as a figure; copied picture files are copied as above. A copied text is pasted as text.

## Review
Revising as on paper: the pages frozen, notes written on them, the source changed with the notes in sight
(the author, 2026-12-28). The `.typ` files stay what counts.

**Three modes** in a Typst file, on the mode switcher ([zen.md](zen.md), "The mode switcher"): **Write** (the source and
the pages now; blue), **Review** (frozen pages to write on, the source beside them; red, as ink) and **Read only**. Write →
Review → Read only → Write.

- **Review** shows the **newest review copy**; where there is none, one is made of the pages now. It is a tab of its own,
  next to the source's, so its notes are saved, undone and closed as in any PDF; the source panel beside it is the
  document's source, written on as in Write.
- **The frozen pages do not change** while the source does: the pages are made again in the background (for the errors
  and the source's own tab), not shown there.
- **The way between them stays exact** after the source changed: each copy keeps the texts it was made of (the `.typ`
  files and the bibliography, in `<copy>.source/` next to it), whose pages are made once more when it is opened. The
  cursor's place is marked on the frozen pages, and a tap on them (with the hand, or Ctrl + click; the pen writes) goes
  to the source; between the texts then and now places are found line by line (`typst/TextMap.h`: lines that stayed,
  the same beginning or end of a changed line). Also in a chapter (`#include`d file) and from one file to another: a tap
  on a chapter's text puts that chapter into the source panel, beside the frozen pages (its tab opens behind them). Till
  the copy's texts are made (a moment after it is opened) a tap goes by the pages now.
- **The place in view goes along**: going from the frozen pages to the source's own tab and back (the mode switcher,
  the snowflake, the tabs), the other shows the same text at the same height: the text nearest the middle of the view is
  found in the source as it is now and on the other pages, also after pages came or went in front of it (where there is
  no text there: the same spot of the same page).
- **Ctrl+S** saves the notes on the copy and the source. **Undo** is of the notes, and of the source while its editor
  has the keys (a tap into it; drawing on the pages gives them back).
- **PDF only**: the chip's switch hides the source, and the frozen pages are as wide as the window, written on as any
  PDF with notes; **Source beside** brings it back (only where there is room for both).
- **Frozen | Now**: the snowflake in the view pill switches straight between the frozen pages and the pages now (Review
  and Write), as long as there is a copy (`typstFrozenButton`).
- **A small chip in the top right corner** of a copy's pages says that they are frozen ("Review copy"; its tool tip:
  of which file, made when), with **PDF only**, **Write** (back to the source; for a copy opened on its own, from the
  file manager or the library: "Open the source") and **Resolved**, as icons with tool tips.
- **Resolved**: the copy is done with. Its tab closes, it and its texts leave the list, and a note says it goes to the
  bin, with **Undo**. Ten seconds later (or when the next one is resolved, or the window closes) it is in the system's bin
  (`SystemApps`; where there is none, deleted). The next Review makes a new copy of the pages then.

### Review copies
A review copy is the pages as they were at a moment. In the sidebar's **Review copies** tab (only for Typst files):
- **Make a review copy**: the pages as they are now (with an error: the last pages without one, and it says so) become a
  PDF in the hidden folder `.review` next to the document's main file, named by it and the time: `main 2026-12-28
  15.40.pdf` (twice in a minute: `… (2).pdf`). It is a **PDF with notes** from the start ([hybrid-pdf.md](hybrid-pdf.md)):
  written on, Ctrl+S saves into it without asking where, the notes stay editable here and other PDF apps show them.
- The list: the newest first, each with its time and "With notes" once it was saved after it was made. **A tap opens
  it**, frozen pages as in Review. ✓ beside it: **Resolved**.
- Its menu (⋮, a right click, or a finger held on it):
  - **Compare with the pages now**: it opens beside the current pages as the tab's reference
    ([reference-view.md](reference-view.md)): the old pages with their notes on one side, the new ones on the other,
    scrolled together if wanted.
  - **Copy to the library**: a copy with its notes, by the same name, next to the main file if that is in the library
    (else into the library's folder), where it is found as a document of its own.
  - **Show in the file manager**.
- Not yet: the changes between two copies marked on the pages.

## The pages
- They are made again **250 ms after the last key**, off the UI thread, always of the newest text. Files the document
  reads (pictures, `#include`, `.bib`, `.csv`) are watched: saved by another program, the pages follow.
- **Nothing jumps**: the pages keep their place and zoom. Pages that look the same are not drawn again, the others show
  their old picture until the new one is there. (More than eight pages coming or going at once: all are drawn again.)
- **Read only for the pen**: no ink on the pages; text in them can be selected and copied, links in them work.
- **Errors and warnings** stand below the source, each with its line, and are underlined in the text and marked at the line
  numbers. A tap goes there; one in an included `.typ` opens that file at its line. With an error the **last good pages stay**,
  and a note over them says "Older pages".
- **A text that takes long**: after 1.5 s the window says that it is working, with "Stop"; after 30 s it is given up and
  "Try again" is offered. A change of the text gives up what has run for more than 4 s. Writing, scrolling and closing the
  app go on meanwhile.

## Both ways between text and pages
- **A click or tap on the pages**, with the mouse, the pen or a finger and whatever tool is in hand, puts the source's cursor at the text, formula or picture that stands there. (Not one that
  follows a link, clears a selection, drags or scrolls; a double tap still zooms, a double click still selects the word. The
  keys stay in the source if they were there; else a tablet's keyboard stays away.) What comes from an included file is named with its line.
- **The cursor's place** is marked in the pages. Moved with the keys or a click, the pages scroll to it if it is not in
  view; while typing they stay where they are, and move only if they showed the place and the new pages have taken it out of
  view.
- What was typed since the last pages is counted in, both ways.

## Narrow windows
From 720 px of width on, the source and the pages stand side by side; the edge between them is dragged, and each window
size keeps its share. Narrower, **one at a time**: "Source" on the pages and "Pages" in the row of the source change
between them, each at the place of the other. A file with text opens with its pages, an empty one with its source.

## What a document may read
Files **of its own folder and below**, nothing else: `../` out of it, a symbolic link that leads out, and the network are
refused with a message at the place. (`/pictures/a.png` is from the document's folder, as in Typst.) A file above 256 MB
is refused. Packages and fonts: see below.

## Included files
A file that another one includes (`#include "chapters/one.typ"`, or imports) shows **the pages of the document it is a part
of**, with its own text in them. A strip above the source says so ("A part of ../main.typ"), and **On its own** makes its
pages alone. The document is found:
1. from what the open tabs' last pages read, else
2. among the `.typ` files of its folder and up to four folders above (a `main.typ` first) that name it in an `#include` or
   `#import`, then the one that includes that one, and so on.

Its errors, the cursor's place in the pages and a click on the pages are then this file's. A click on text of another file
of the document opens that file at its line, and its pages show the place clicked.

**One compile per document:** the document's own tab, if it is open, else the first open file of it, makes the pages; the
other open files of the same document take them (a copy of the PDF each, and the places and errors as they are in that
file). Opening a file of a document whose pages are there shows them at once, without making them again. **Texts not saved yet win over the disk:** what is typed in one open file is in
the pages of the others of the same document, which are made again a moment later.

## Fonts
A document can use, in this order (a font found earlier wins over one of the same name found later):
1. **Font files of its own folder and below** (`.ttf`, `.otf`, `.ttc`, `.otc`, also in a `fonts/` or `assets/` folder), as in
   the Typst web app.
2. **The folders of `TYPST_FONT_PATHS`**, as the `typst` program has them.
3. **The `fonts/` folder of each package it uses**, how templates bring their fonts. Typst itself doesn't do that yet.
4. The fonts that Typst brings, and the machine's.

Hidden folders are skipped, and at most 20,000 entries are looked at. The fonts are read once and kept while their
files stay the same; whether they changed is looked at again after 3 seconds at the earliest.

## Packages
A document's `#import "@preview/…"` and `"@local/…"` packages come from **Typst's own package folders**, the same ones the
`typst` program uses, so a package installed for one is there for the other:
- **Put there by hand** (`@local/…` among them): `TYPST_PACKAGE_PATH`, or `~/.local/share/typst/packages/<namespace>/<name>/<version>`.
- **Downloaded:** `TYPST_PACKAGE_CACHE_PATH`, or `~/.cache/typst/packages`.
- On Windows these are `%APPDATA%\typst\packages` and `%LOCALAPPDATA%\typst\packages`, on macOS
  `~/Library/Application Support/typst/packages` and `~/Library/Caches/typst/packages`; on Android both are in the app's own
  storage, which no file manager reaches.

When packages are missing, a blue box above the errors **lists all of them at once**, not just the first one Typst stopped
at. It does that by reading the imports of the document, of the `.typ` files in its folder, and of the packages that are
already there (but not their `docs/`, `tests/`, `examples/` and `template/`, which aren't what they give). Nothing is
downloaded until the user agrees:
- **`@preview` packages** (Typst Universe) are named with the address they come from
  (`https://packages.typst.org/preview/<name>-<version>.tar.gz`) and the folder they go into. **Download all** fetches them one
  after the other (with a 60-second timeout and a 64 MB limit per archive), unpacks them and makes the pages again. If they
  need packages of their own, the box asks again for those.
- **Other namespaces** (`@local/…`, such as a template that is only on GitHub) can come from a **tag of a public Git
  repository**: the box has a field for the repository's address (`https://github.com/owner/name`, also without
  `https://` or with `.git`) and **Get**. The app downloads the tag's archive, trying `v1.2.3` first and then `1.2.3`,
  in the form GitHub, GitLab (any host with "gitlab" in its name) or Gitea/Codeberg give it. It goes into the folder of
  packages put there by hand, where the `typst` program finds it too. The address is kept beside the package
  (`<namespace>/<name>/.xqt-repository`), so the field is filled in for its next version; it is still only fetched
  after **Get**. Private repositories (which need a login) aren't supported: put those in place by hand, as the box says.
- **Not now** hides the box until another package is missing. If a download fails, the box says which one and why, and
  offers **Try again**.

The app downloads (with Qt Network, `NetFetch`, so tests never touch the network). The Rust library only unpacks: it
puts a Universe archive only into the folder of downloaded packages and a repository's only into the folder of packages put
there by hand (never `@preview` from a repository), lifts a repository archive's one top folder, checks that `typst.toml`
names the package and version asked for, refuses archives that unpack to more than 128 MB, never keeps file permissions or
extended attributes, and puts a package in place only once it is complete. A package's files may only be
read from inside its own folder, and changes to them aren't watched as the document's files are.

## Export
⋮ → Export as PDF writes the document's PDF, tagged for screen readers (suggested next to the source, `report.pdf`), with
what was typed a moment ago. With errors in the text it is the PDF of the last good text, and that is said.

## How it is built in
```
TypstPanel.qml, TypstPages.qml ── app.typst (TypstControl) ── TypstDocument, one per open .typ
                                                                │ text after a pause      ▲ pages, errors, places
DocumentSession (the text is the document; TypesetPages.cpp)    ▼                         │
CanvasView (the PDF's pages, as any PDF's)                  TypesetQueue (one worker) ── Typesetter
                                                                                          └ RustTypesetter → libxqt_rust.so (.dll, .dylib)
```
- The text file is `TextFile` with `Kind::Typst`; what is saved, compared and recovered is `DocumentSession::currentText`.
  `setTypesetPages` exchanges the pages for those of a new PDF without a step to undo and tells the views only which
  pages look different (Typst's hash of each page).
- `TypesetQueue`: one thread; a waiting text is replaced by a newer one of the same document. It never waits for the
  compiler when something closes ([ADR 0005](../decisions/0005-memory-owners.md)).
- The compiler: [ADR 0009](../decisions/0009-rust-library.md). Typst cannot be interrupted, so a compilation without an end is
  abandoned with its threads, on Linux and Android at the lowest priority. The library's allocator stops an engine at **a quarter of the machine's
  memory, 512 MB to 2 GB**. What Typst remembers between two texts stays until the window closes, less of it as the limit
  comes near.
- Places are found through the spans that Typst keeps for each glyph, as its own `typst-ide` does (`qt/rust/src/places.rs`).
- Tests: `qt/scripts/rust-build.sh --test` (the crate), `xqt-typst-tests` (the module), `TypesetPagesTest` (session),
  `TypstFilesTest` (shell), `TypstUiTest` and `TypstRealUiTest` (the window; pictures with `XQT_TYPST_SHOTS=<folder>`, times
  with `XQT_TYPST_BENCH=1`). What needs the library skips without it; the rest runs with a fake compiler.

## Measured
In the cloud container (4 cores, software renderer, `XQT_TYPST_BENCH=1`, 2026-12-28), from the key to the new pages on the
screen; 250 ms of it are the pause:

| | 2 pages (the test report) | 102 pages (100 chapters with formulas and tables) |
| --- | --- | --- |
| First pages after opening | 0.06 s (0.2 s with the library's start) | 0.44 s |
| Key to new pages (median, longest of ten) | 0.26 s, 0.28 s | 0.50 s, 0.52 s |
| ... of it compiling, showing | 6 ms, 10 ms | 0.20 s, 0.04 s |
| Memory of the whole app | 0.43 GB | 0.96 to 1.13 GB (the same PDF opened as a PDF: 1.2 GB) |
| ... of it held by the compiler | 30 MB | 0.1 to 0.2 GB |

## Later: pages drawn by Typst
Not built; the plan for pages that follow each key (2026-12-29).

**Why.** On a 151-page thesis (8 cores), a key costs 25 ms of layout in a late chapter and 260 ms in the abstract
(Typst redoes only what the change touched), but always 140 ms more for writing the PDF of all pages (that part is not
incremental) and 30 ms for the index, and then the app reads a 5 MB PDF. A shorter pause alone does not change that.

**The plan: one rule, no switch-over.** In a Typst tab the pictures of the pages always come from Typst's own drawing
(`typst-render`, of the same release as the compiler) of the pages it has just laid out, at the zoom shown; the PDF is
still written, but only for what needs one: selecting text, search, links, export, review copies and notes. The seam
is where a page's picture is made: pages whose hash did not change keep their picture as now, a changed one is drawn
from the layout. Sync already works from the layout. A review copy is a real PDF and stays drawn from it.

**Not this way:** drawn by Typst while typing and by the PDF after a pause. Every page would have two pictures that may
differ (smoothing, hinting), the text would flicker when the PDF comes, and every feature would have to know which one
is shown.

**What stays a risk:**
- Selection and search work on the PDF before for the ~150 ms until the new one is there.
- Pictures, gradients or unusual fonts may look slightly different from a PDF viewer.

**Power, later: the PDF only when it is needed.** Drawing by Typst alone makes the pages come sooner but saves little
power: the PDF of all pages is still written and read after each compile, and both ways of drawing cost the CPU about
the same (not measured). The saving comes with a second rule: the PDF is written after a longer pause (about 1 s without
a key), or at once when text is selected or searched, or the document is exported or a review copy is made. While
typing, a key then costs the layout and the drawing of the pages in view; in a late chapter of the thesis about 25 ms
instead of about 200 ms and reading 5 MB, so well over half less CPU per key (estimated). Where the layout itself is
long (260 ms in the abstract) less is saved. The cost: while typing, selection and search may be up to a second behind
the pictures; the pictures stay on the one drawing path, so nothing flickers.

**First, a cheap test** that changes nothing in the app: draw some pages of a large document both ways, compare them
pixel by pixel, and time a key with the new drawing (and what drawing a page costs either way, for the power rule).

## Limits of this version
- Linux only, and the packages do not bring the library.
- No finding of all uses, renaming or formatting ("Writing help"). On a phone and a tablet, no description of a thing (it
  comes with the mouse) and no way to its definition (F12, Ctrl+click).
- No ink or notes on the pages (export the PDF and write on that).
- A card shows the first lines of the source, not the first page.
- A tab undocked into its own window loses its undo history (the text stays).
- No "Save as" (as for every text file): rename or copy it in the library.
- What cannot be caught: a stack overflow in the compiler would end the app (it checks its own depth, and has 64 MB).

## On the device
- [ ] "Open with" Xournal Qt on a `.typ` in the file manager (with an installed package).
- [ ] Writing with the on-screen keyboard on a tablet: the row of tools above it, the cursor's line in view, words from the
      keyboard's own suggestions arrive once.
- [ ] A tap with a finger and with the pen on the pages puts the cursor there; scrolling and pinching do not.
- [ ] A laptop on battery: typing in a long document (fans, heat).
- [ ] Review: write notes on the frozen pages with the pen, change the source, tap the notes' places (hand tool, Ctrl +
  click); Frozen | Now; Resolved and Undo.

## Decisions for the author
1. **Ship the library in the Linux packages?** 50 MB, 15 MB in the package; it makes the whole package GPL version 3
   (Typst is Apache-2.0). Then a CI job has to build it. Proposed, not added: a job of its own in `xqt-build.yml`, run when
   `qt/rust/**` or `qt/src/typst/**` changes, on Ubuntu 22.04 (for its old glibc), Rust pinned: `qt/scripts/rust-build.sh
   --test`, `qt/scripts/rust-build.sh`, `xqt-typst-tests` and the UI tests `Typst*` with the library, the library kept as an
   artifact for the packages; cargo's folders cached by `Cargo.lock`.
2. **In the app or as a program of its own?** Now in the app (the only way on phones). A program of its own could be killed
   with all its memory, and a crash of it would not take the app along ([ADR 0009](../decisions/0009-rust-library.md)).
3. **Packages:** decided and built: downloaded after the user agrees to the list (see "Packages").
4. **The machine's fonts** are offered to documents, as in the `typst` program: a document can then look different on another
   machine. Or only Typst's own.
5. **Where the keys are after a click on the pages**: as now (in the source only if they were there), or always in the
   source.
6. **The pause of 250 ms**: for short documents 100 ms would do.
7. **Tinymist later?** The writing help is `typst-ide` in the app: it uses the app's own way to read files and packages
   (asked before downloading), works on phones, and adds one crate of the same Typst version. Tinymist (the VS Code
   extension's server) has more (uses, renaming, outline, formatting, more exact suggestions), but it reads files and
   downloads packages its own way and is a program of its own that talks the language server protocol: a second Typst in
   the app, not possible on phones. The app's questions (`Typeset::suggest`, `describe`, `definition`) are where a client of
   it would answer instead; the editor stays as it is. Proposed: only if finding uses and renaming are missed.
