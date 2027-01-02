# TODO

Open work only. The goals behind it are in [VISION.md](VISION.md); how the app works now is in the docs
([qt/docs/README.md](qt/docs/README.md)); what was built is in the [release notes](qt/docs/release-notes/) and in git.

**How to use this file:**
- Each **block** is one branch `qt/<block>` in its own worktree `../xournal_qt-<block>`, merged into `master-qt` by
  the integrating session ([workflow.md](qt/docs/development/workflow.md)). Within a block, each item is one commit.
- Markers: `[ ]` open · `[~]` in progress (write the branch next to it) · `[x]` done in a block, with a one-line
  note of what is left · `[?]` needs a decision from the author.
- When a block is merged, the integrator **deletes** its `[x]` items (what is left stays as new `[ ]` items): the
  behaviour is in its feature doc, the user-visible change in the next release notes, the rest in git.

---

## Git in the library (`claude/git-prototype`; a prototype for the author to try)

- [?] Does it stay, and as it is? [git.md](qt/docs/features/git.md), [ADR 0011](qt/docs/decisions/0011-git-by-libgit2.md) (proposed).
- [ ] Try it on the devices and with real servers ([git.md](qt/docs/features/git.md), "On the device").
- [?] Syncing by itself; SSH; a certificate the system does not know.

## P1 of 2026-12 (`qt/toolbar-p1`; the author's notes sorted into clusters on 2026-12-16)

- [x] Tool bar: no width change by the wheel at all (scrolling over the rail changed pens' widths); five pens at a
  first start; long press on a library card selects it; a tab's "Show in library" / "Show in file manager"; folders
  elsewhere marked in the library menu with their path, kept in the list or not; a phone upright: undo/redo and the
  page number as see-through pills over the page, the dock's width for the tools.
- [x] The options of a tool: the ◢ in the corner of what has options (app items with a list, groups, snips, the tool
  in hand), a tap there opens them; the second tap keeps cycling; the long-press menu only arranges. The curtain and
  spotlight stay in the setsquare's list (they work with any tool).
- [x] Overflowing entries of the left sidebar's menus (`qt/sidebar`): the words of the page sidebar's tabs in the 210 px
  beside the page, the entries with the library's name at every width, the long rows of the phone's sheet.
- [x] A "new" tile in the library grid and the tab overview: a note, a Markdown file, Import, a hint about dropping
  files and folders. Quick note is off the home screen (the tile makes a note there).
- [x] Upstream merge of 2026-12 (`qt/upstream-2026-12`): merged into `master-qt` on 2026-12-27, the undo ring
  buffer at 10,000 steps; the full suite (2068 tests) passes and the golden run against the pre-merge CLI matches 190
  of 191 (the one left: the PDF link export under Bugs, the same before the merge). Not done: the comparison with
  upstream's own binary (needs GTK's development packages).
- [ ] Android: the top bar's blank area at its end (postponed: the author needs the phone).

## The calculator and calculating notes (the author, 2026-12-29)

[calculator.md](qt/docs/features/calculator.md); merged on 2026-12-29.

- [x] ± and Pro (a line in the engine's own language: matrices, statistics, algebra).
- [ ] A grid to type into, once for three things: statistics (mean, deviation, regression), value tables of f(x), matrices and
  vectors.
- [ ] Forms for distributions (normal, binomial, t, χ²) and for systems of equations. A Plot key to the function plotter.
- [x] The keys and Pro share one session (history, Ans, values, functions), and the engine keeps several apart.
- [x] **`calc` cells in Markdown** ([calc-cells.md](qt/docs/features/calc-cells.md)): a code block whose lines are calculated by the calculator's
  engine, with units, vectors and small matrices, values going on from cell to cell. Decided by the author (2026-12-30):
  - The output is plain Markdown below the block, kept in the file, so it makes sense without xournal-qt. Only what the app wrote (an
    invisible marker) is ever replaced. Always from top to bottom, by itself.
  - Also in Markdown boxes on a page, where the output is page content.
  - A document has a session of its own (`calc::Session`) and never uses the calculator's values: the same file gives the same results
    anywhere.
  - All Markdown texts of a document of pages share their values, in reading order (as a notebook); one undo step for all of them.
  - No live typing from the calculator into a cell. Its lines are tried out there, chosen in the history and put in with "Insert into
    cell"; when one needs a value the document does not have, `F = 12 kN` is offered along with it. "Open in calculator" on a cell offers
    the document's session to the calculator.
  - Behind a number a word is the unit (`9.81 m/s^2`), also when the document has a value of that name; the pill says so.
- [ ] For the author, about `calc` cells: to be tried on a phone and a tablet.
- [x] **`js` cells**: only on Run, with the plugins' limits; text, tables, and plots as pictures beside the file.
- [x] An old output of a `js` cell stays and is marked on the page, also a plot whose file is of another run than the text (after an undo).
- [x] Saving, exporting, printing or sharing with old outputs asks first: run all and go on, as it is, or cancel. "Run all" on the pill.
- [x] **Plots of cells, with Matplotlib's words** ([calc-cells.md](qt/docs/features/calc-cells.md)): styles, logarithmic axes, `scatter`, `bar`,
  `hist`, `errorbar`, `fill_between`, functions without limits, and `plot(M(x); x; 0 m; L)` in a `calc` cell. Bins, logarithmic ticks and
  colours are D3's. Left out: 3D, heat maps, animation, anything interactive.
- [ ] Plots, when missed: `subplots`; error bars from `±` values and other styles in `calc` cells.

## The round of 2027-01 (picked by the author on 2026-12-27)

The blocks, the agreed design and what needs the laptop with the phone: [the handoff](qt/docs/agents/handoff-2027-01.md).
A `qt/input-feel`, B `qt/sidebar`, C `qt/capture` (after B), D `qt/markdown-writing`, E `qt/mode-toolsets`, F
`qt/documents-p2`, G `qt/recordings-sidebar`; on the laptop: L1 the Android top bar, L2 the device pass, L3 the
touchpad glide.

- [x] "Add a page" asks which page, with a choice kept in the document (`qt/documents-p2`;
  [add-page.md](qt/docs/features/add-page.md)). Left: the taps on a tablet and the phone.
- [x] "Copy files I open into the library", a setting, off by default (`qt/documents-p2`;
  [library.md](qt/docs/features/library.md), "Files opened from elsewhere"). Left: opening from the file manager on a
  real desktop.

Block A (`qt/input-feel`; [scrolling.md](qt/docs/features/scrolling.md), [toolbox.md](qt/docs/features/toolbox.md)):
- [x] The touchpad glides on after the lift on X11, XWayland (the AppImage) and Wayland; `XQT_LOG_INPUT=1` prints the
  phases, the deltas and the speed. Left: L3, how it feels on the laptop (scrolling.md, "On the device").
- [x] One finger scrolls along the axis it started on: canvas, page grid, library. Left: a phone and a tablet.
- [x] A pen with constant width: "Pressure changes the width" in each pen's editor. Left: nothing.

Block C (`qt/capture`; [todos.md](qt/docs/features/todos.md)):
- [x] To-do lists to write in, reorder and link to documents, and a document's own ones beside it. Left: the taps and the
  drag on a tablet and the phone.
- [x] Audio memos of the library ([audio.md](qt/docs/features/audio.md), "Memos"); "New memo" and "New to-do" in the launcher.
  Left: the microphone and the shortcuts on the phone.

Block G (`qt/recordings-sidebar`; [audio.md](qt/docs/features/audio.md), "In the app"):
- [x] A document's recordings in its sidebar, and a speaker mark on pages with one. Left: nothing.

Block B (`qt/sidebar`), built:
- [x] The library's sidebar in the library tab. Left: the swipe
  from the left edge against Android's back gesture is for the device pass.
- [x] Folders | Files, kept per library.
- [x] The Library tab in a document's sidebar.
- [x] The quick switcher (Ctrl+P; Print is Ctrl+Shift+P). Left: a user who gave one of these keys to another action has
  it twice until they change one (Settings → Shortcuts marks it).

- [x] **E `qt/mode-toolsets`**: a set of tools for each mode, read only that changes nothing (the mode switcher is the
  one way back), read only for `.md` and `.txt` (their text selected and copied), a `.md` as its source, smaller bars in
  a small window. Left:
  the look on a real phone (the device lists of
  [toolbox.md](qt/docs/features/toolbox.md), [zen.md](qt/docs/features/zen.md) and
  [adaptive-layout.md](qt/docs/features/adaptive-layout.md)).

- [x] Block D, Markdown that can carry a paper ([md-references.md](qt/docs/features/md-references.md),
  [md-images.md](qt/docs/features/md-images.md)): size and color, a small set of HTML, numbers, references and footnotes
  as in Pandoc, the menu of a picture. Left: the points under "Markdown and text" below, the device checks in the
  feature docs.

### Noted, not picked for 2027-01 (the author's notes of 2026-12-27; kept so nothing is lost)

Picked or not on the author's picker page; move a point into a block when it is picked.
- **Later (core):** faster startup, the first page shown sooner when a PDF is opened from the file manager; quick
  notes on Android (a widget or a launcher shortcut for a text, pen or PDF note); drawings inside a text document
  (a drawing area in Markdown, which also covers pixel drawing); the desktop note-taking check (a PDF on one side,
  Markdown notes on the other, linked); more typesetting: the `.bib` and references table (waits for the Rust
  decision on the `typst` branch, `qt/research/typst/`).
- **Platforms:** iOS (the plan and what was found out: `qt/docs/development/ios.md`); low-latency pen input with the Samsung
  and Onyx SDKs (first step: Android's batched stylus samples, without new debt); Android printing, tested on the
  emulator (needs KVM on the laptop).
- **Ignored for now:** publishing (Windows Store, Play Store, F-Droid, Flatpak, a website with install
  instructions, getting started and tutorial videos, then promotion; note: Play rejects `MANAGE_EXTERNAL_STORAGE`);
  reading users' issues upstream and here, teaching use cases first; the author using it daily with sync; old
  Xournal++ text mode beyond what opens today; new Word or Excel files from the file tree; LaTeX sync and source
  editing (a plugin later, if ever).
- **Dreamer:** a demo video with a mechanical design; an agent answering questions about that design's issues; what
  would make the app a real knowledge and thinking powerhouse (research: AI, other tools such as Obsidian,
  Heptabase, LiquidText, MarginNote, checked against VISION.md).


The plan, the five reviews and the reasons: [qt/docs/review/2026-10/README.md](qt/docs/review/2026-10/README.md).
All four waves are merged (2026-10-07). The architecture overview:
[qt/docs/architecture/README.md](qt/docs/architecture/README.md), generated from `architecture.yaml` by
`qt/scripts/architecture/generate.py` (`--check` runs in CI).

- [ ] The proposals of the review of 2026-12, by value ([qt/docs/review/2026-12/README.md](qt/docs/review/2026-12/README.md)):
  feature objects out of `AppController`, the largest UI test files split, a precompiled header, work on the UI thread.
  For the author: its points 5 and 7, and whether the library and the document get one sidebar.

### What the merged blocks left (checked against the code, 2026-10-07)
- [ ] App: the canvas names with rules of their own still on `app`: `copySelection` (the reference's own copy),
  `pasteElements` (a text file's fixed pages, the reference only when written in), `selectAllOnPage`,
  `clearSelection`, `navigateBack/Forward` and `canGoBack/Forward` (across documents: AppLinks), `goToPage`
  (test-only), and the per-document properties (`pageNumber`, `pageCount`, `zoomPercent`, …): with their feature
  objects (app-cpp E–N, which get a `WindowContext`). MoreMenu/AppButtons/ToolboxMenus still name dialog ids (qml B3:
  `actions.*` for them).
- [ ] Shell: the favourite as a role of `RecentFiles` (the Recent grid still asks `app.isFavouriteFile` with
  HomeView's `favouriteRevision` counter); `Stickers`' `CoverRole` is still "preview" for the sticker picker.
- [ ] Shell: `readJsonObject` (`shell/JsonFile.h`) next to `fileio::readFile`, and PdfHistory's `gzip`/`gunzip`
  internal, once the session block is merged; "preview" in MainWindowTest test names (with the tests block).
- [ ] Session: **the plain autosave still runs on the UI thread** (risk 7; `DocumentSession::autosave` builds the XML
  under the read lock and gzips and writes it there). Not moved in `qt/session-rest`, because a worker needs: (1) a
  synchronous path kept for `AppController::autosaveAll` when the app goes to the background (Android may kill it
  right after; `RecoveryTest.goingToTheBackgroundWritesTheAutosaves` checks "autosaved at once"), so `autosaveChanges`
  needs a "now"/"in the background" choice from its two callers; (2) the copy taken as a save does (`snapshotOf`
  under the read lock, `PictureSaveHandler` on the worker, `updateDocumentInfo` back on the UI thread under the lock,
  as `finishWrite`); (3) an order with saves: an autosave written after a Ctrl+S that started later is newer on disk
  than the saved file but older in content, and recovery would offer it, so it is dropped in its last step when a
  save finished since its copy; (4) the session's destructor waiting for it; (5) `undoRedo->documentAutosaved()` only
  for a copy that is written. Also: `prepareSave` writes a missing attached `name.xopp.bg.pdf` with poppler under the
  read lock (`SaveHandler::visitPage`); the save copies it on its worker instead (`writeAttachedPdf`), the autosave
  should too.
- [ ] Canvas: upstream's elements compute their size lazily (`Element::getBoundingBox` → `calcSize`, `mutable`) also
  under the shared document lock: two render threads, or a render and the UI thread copying a page for a save
  (`Text::clone`), compute it at once. Same values and the flag set last (the fork's seam), but a data race
  (suppressed in `qt/tests/tsan.supp`). Fix: compute the size before an element is shared, or a seam that makes the
  cache safe.
- [ ] Tests: ThreadSanitizer does not check `QThreadPool` jobs against the thread that started them, nor calls queued
  to another thread (Qt is prebuilt without TSan, its hand-off invisible; suppressed). A Qt built with
  `-sanitize thread`, or `__tsan_release`/`__tsan_acquire` at the hand-off of `ImageWorkers`/`BackgroundJobs`/the
  session's worker, would check them. Optionally a CI job (about 15 min for canvas and shell on 16 cores).
- [ ] Upstream: `QPdfExport::overlayAndSave` gives `QPDFWriter` a temporary file name (`u8string().data()`); qpdf keeps
  the pointer and reads it for the `/ID` (valgrind: a read after free). Offer the fix upstream (the fork's own writers
  were fixed in `qt/canvas-rest`).
- [ ] Tests: the `qpdfCheck` (10), `makePdf`/`drawStroke`/`addStroke` variants and the quick tests' `wait` copies into
  `qt/tests/support`; the fixed "settle" waits without an observable state (`XQT_WAIT_LOG` ranks them:
  AdaptiveLayoutTest's `resize` 150 ms and `click` 50 ms, the SetUp waits of MainWindowTest and ToolboxTest); a
  `slow` label and dropping the CI's `--repeat until-pass:3` (infra B2 4–5); `MainWindowTest` split by feature.
- [ ] Docs: **the author enables GitHub Pages once** (Settings → Pages → Source: GitHub Actions; a private
  repository needs a paid plan, [ci.md](qt/docs/development/ci.md)), then `xqt-pages.yml` publishes the interactive
  architecture page.
- [ ] Docs: the settings keys table in `architecture/data-on-disk.md` once they are typed (B13); the macOS, Windows and
  Android paths there tried on a machine.

### Later rounds (from the reviews, not started)
- [ ] The feature objects out of `AppController` (app-cpp E–N, `app.versions` first as the template) · `CanvasView`
  steps (infra B8, B9) · the `CanvasInput` split (B11) · non-view code out of `canvas` (B12) · `DocumentSession` split
  (session 4) · one PDF-writing entry point (session 7) · `LibraryService` and a list-model base (shell 6–8) · typed
  settings (shell 10, infra B13) · module-qualified includes and one CMake file per module (infra B4, B5; shell 13) ·
  `DocumentCanvasItem` split (app-cpp O) · shared small QML components (qml B11).

## One source editor (`qt/source-editor`; the author, 2026-12-29; [ADR 0010](qt/docs/decisions/0010-one-source-editor.md))

One editor for Typst, Markdown source, `.txt` and code; the focus is prose and the code blocks in it. In this order:
- [x] The editor as a part of its own (`qt/src/editor`, `SourceEditor.qml`), Typst on it; nothing changes to the eye.
- [x] Text size (Ctrl + `+` / `-`, wheel, pinch), and Settings → Source editor.
- [x] Changeable keys: the editor's shortcuts and a keymap to start from (Standard, JetBrains) in that page.
- [x] Writing prose: lists, pairs around a selection, an address pasted on a selection, words counted.
- [x] Lines moved, doubled, deleted; matching bracket; go to line; all hits marked; code blocks by their language.
- [x] The Markdown beside a page in it.
- [x] `.txt` and code files in it, filling the window (typing in a 2 MB file stays smooth).
- [x] The source of a `.md` in it, beside the formatted pages.
- [?] The typing of source on A4 pages is not used any more; its code goes (`MdRaw`'s markers, `MarkdownFile::showSource`,
  `CanvasView::showTextSource`, the raw and plain ways in `MarkdownEditor`) **once the author has tried touch on Android**:
  source-editor.md, "On the device".
- [x] An outline (Ctrl+Shift+O): headings, Typst's labels.
- [?] **Vim motions** in it: at all (those who use Vim may well stay in it, with the compiler in a terminal), and how
  much: motions and operators, or also text objects, `.`, registers, macros, `:`? Prepared is only the place for a layer
  that sees the keys first.

## JavaScript plugins (`qt/js-plugins`)

The author's decisions of 2026-10-09: [ADR 0008](qt/docs/decisions/0008-js-plugins.md); the research:
[js-plugins-research.md](qt/docs/review/2026-10/js-plugins-research.md); how it works: [plugins.md](qt/docs/features/plugins.md).
- [ ] Plugin data on elements, what is left: the clipboard format of a selection of notes with elements
  (`MixedSelection`) carries neither the data nor the Markdown mark; a plot ungrouped by hand is found by the id in
  its description (copies of it that were ungrouped too would be replaced together).
- [ ] The operations layer `qt/src/ops`, what is left: stable element ids (`xqt-id`) instead of per-call references;
  peers' and agents' principals (only the plugin principal is built).
- [ ] The host `qt/src/plugins`, what is left: a file watcher for authors (Reload is by hand); `async`/`await` is not
  in Qt 6.7's engine (documented).
- [ ] The UI, what is left: plugin icons that are files show in the bars, but the catalog and ⋮ show the plugin icon.
- [ ] The live dialog with the preview on the page, what is left: the old plot stays visible under the preview while
  it is edited; the preview's frame on a turned canvas is its bounding box.
- [ ] The function plotter and the example ports, what is left: TODO "Plotting" below; tick labels can touch a curve
  (no halo).
- [ ] `xournal-qt-cli plugin list | run`, what is left: the CLI's own picture export draws Markdown boxes as their
  source (as before for every box: the CLI's export does not install the Markdown renderer).
- [ ] Plugins on Android and iOS: "Install from file…" (a zip) in Settings → Plugins (the user's plugin folder is in
  the app's private storage there); the device checks of plugins.md "On the device".

## The presenter's console (`qt/presenter`)

The author, 2026-10-11 (the console on a second screen as presenting on one screen, the tools and the laser pointer,
a pill for the time, a grid to jump; zooming in on the console to write details): [presenter-view.md](qt/docs/features/presenter-view.md).
- [ ] The console is presenting as on one screen, what is left: the device checks of presenter-view.md (projector,
  clicker, tablet).
- [ ] A page narrower than the window (A4 upright, a slide with its space for notes beside it) shows the neighbouring
  pages beside it while presenting, on one screen as on the console (presenting's layout is a row of pages). Black
  there needs the canvas to draw only the presented page while presenting.

## The handwriting search always on (`qt/hwr-always`)

The author, 2026-10-13: "The model is small and fast, I would like to have it on always per default on all platforms.
Remove the different cases to handle, just always on. If power consumption really becomes a problem we fix it later."
[handwriting-search.md](qt/docs/features/handwriting-search.md), "Work and power" and "Decisions".
- [ ] "Search handwriting" on by default, what is left: the device check of a laptop and a phone on battery
  (handwriting-search.md, "On the device").

## Decisions for the author
- [ ] Reading library cache packs from the other cache location (shell review §4 #15) stays: it also serves read-only
  folders with a cache of their own. Remove it?

- [?] **PDF engine**: MuPDF (AGPL) or stay on poppler? A branch `qt/mupdf` (not merged) had MuPDF behind
  `-DXQT_WITH_MUPDF=ON`: faster at 1× (2× on text, 4.5× on scans) and with threads, not faster at 4×, about twice the
  memory; pdfium has one global lock. Proposal: retest with MuPDF 1.26 after the HiDPI fix, then decide. Before
  comparing: `PdfCache` holds its lock for a whole render, so one view's visible pages are drawn one after another.
- [?] Highlighter opacity per stroke (0.8 on dark paper): needs an upstream seam; today strokes keep upstream's
  fixed opacity.
- [?] Two-column Markdown (`<!-- xqt:columns 2 -->`): researched, doable but not easy (pagination, search and the
  editor's hit test need column cases); not built.
- [?] Qt's own `ToolSeparator` / `MenuSeparator` stay uneven at fractional scales.

## Bugs

- [ ] **A PDF export with links fails on cairo 1.18.4 (Kubuntu 26.04)**: `test/files/load/links-fileversion-5.xopp`
  exported to PDF gives "Error while finalizing the PDF Cairo surface / Cairo error: invalid tag name, attributes, or
  nesting" and an unreadable file, before and after the upstream merge of 2026-12 (found by the full golden run with
  the pre-merge CLI as the reference). `LinkView::draw` wraps `pango_cairo_show_layout` in `cairo_tag_begin(LINK,
  "uri='…'")`; find which link (non-ASCII host or address, the `&` of a query) cairo rejects, and check upstream.

- [ ] Pasted text was white, what is left: a Markdown box started in the panel (`AppController::startMarkdown`) and a
  new plain text of `TextEditor` still take the color of the tool in hand; both are reached with the text tool in
  hand, except the sticky note pill's "Text" with a select tool in panel mode. Untested: make them the text tool's
  too, with a test.
- [ ] **Android: the top bar scrolls into a blank area at its end** (about the last quarter; the author on 0.8.0).
  Not reproduced off-screen. Likely the buttons pinned before "+" (`Toolbox.leadingTail`) take room while hidden.
  Needs the device (adb, a screenshot scrolled to the end): postponed by the author.
- [ ] **A touch on the "pages with hits" filter can make the maximized window half as high** (old, touch only,
  KWin; also the page grid button). Suspect a touch whose item disappears mid-touch, taken by KWin as a window
  gesture. Next time: `XQT_LOG_WINDOW=1`, look for a touch cancel before the resize.
- [ ] **Qt 6.8.4 (conda-forge, QML compiled ahead of time): two UI tests fail every time**, on 0.8.0's `master-qt`
  too; the CI's Debian 13 (Qt 6.8.2) passes them. `HomeScreenTest.theFavouritesChipShowsOnlyStarredDocuments`
  (in MainWindowTest.cpp) segfaults at its start, with nothing logged; `ToolboxTest.theTopBarShowsTheStoredArrangement
  AndScrolls`: at 1000 px the top bar does not scroll (`scrolls` false, no end fade). Both pass on 6.9.3 and 6.11.2.
  Build: `~/xqt-env68` via `XQT_QT_SPEC=qt6-main=6.8 qt/scripts/cloud-env.sh`, `-DXQT_FAST_DEV=OFF`. gdb needs ptrace,
  which the training server does not allow.
- [ ] **Qt 6.11.2** (the Android build's Qt, conda-forge on the desktop): the whole suite passes but
  `AdaptiveLayoutTest.theHomeScreensPlusAndViewMenusWork`, every time: at 412×915, after "Open a file…" the star
  does not switch Recent to the library's favourites (`page` stays 1); the off-screen file dialog likely still takes
  the click. Also logged there and on 6.9: `StickerPicker.qml:46/47` "Cannot read property 'width'/'height' of null".
- [x] Nothing ran the tests on the Qt the Android APK ships (6.11.2): since 0.13.1 the CI's Ubuntu 22.04 job runs the
  full suite on Qt 6.11.2 from qt.io (`qt/scripts/linux-qt.sh`), as the AppImage ships it. There (first run, in a
  4-CPU container) `AdaptiveLayoutTest.theHomeScreensPlusAndViewMenusWork` passed.

## Flaky tests
- [ ] **Qt 6.11.2 from qt.io on Ubuntu 22.04** (the first full run, 4 CPUs, 2026-10-29): all 2048 passed with the
  CI's repeat, but four UI/shell tests segfaulted once in their first 0.15 s with nothing logged
  (`LibraryHandwritingTest.aDocumentSavedBeforeItsHandwritingIsReadIsFoundInTheLibrary`,
  `ReferenceMode.theSameDocumentBesideItselfPopsOutIntoItsOwnTab`, `Sketches.aSharpThumbnailGivesThePageItsSketch`,
  `Sketches.theyGetSmallerWhenManyPagesAreOpen`), and `TextPdf.picturesAreCarriedInsideAPdfTextDocument` once did
  not resolve its picture. Each passed on the next try. (`Sketches.*` also waited 20 s for their sketches there, and
  on GitHub 3 of 3 tries: their workers run at SCHED_IDLE, Qt 6.8 as 6.11, and get no CPU beside the UI tests. They
  run alone now, `RUN_SERIAL`.)
  The crashes at start look alike: get a backtrace (`ci-container.sh jammy`, gdb) before calling them flakes.
  **One cause found** (2026-12-27, block A, a core dump on Qt 6.9.3; about 1 start in 120 under load, the app too):
  `plugins::Watchdog` starts its `thread` before the members declared after it (`engine`, `deadline`, the flags) are
  set, so `run()` can read a garbage `engine` and interrupt it (`Watchdog.cpp:87`). Block E found the same in a core
  of `PastedPdfPages` at 0.06 s; both fixed it the same way (`thread` declared last, `WatchdogTest`). Another crash at start now is a
  new one: get its backtrace.
  `TextPdf.picturesAreCarriedInsideAPdfTextDocument` again in 2027-01, 9 of 100 runs alone on 4 CPUs. Not looked into
  further; a likely place: two threads (the tab, the library) open the PDF at once, and `extractPictures`
  (`HybridOpen.cpp`) removes the unpacked folder and puts its own there while `DocumentImages::unpack` reads it.
- [ ] Under heavy load (four agents building, 2026-10-07) `StickerToolTest.theSelectionBecomesAStickerOfTheLibraryAndIsOnTheClipboard`,
  `ToolboxTest.aToolHeldThenMovedIsCarriedToAnotherPlace`, `AdaptiveLayoutTest.theHomeScreensPlusAndViewMenusWork` and
  `ColorChooserTest.theHighlighterTakesHighlightColors` failed once each in a full suite; all pass alone.
  The sticker one, again in 2027-01: `CanvasView::saveSticker` refuses while the job before runs, and that job tells
  that it is done a moment before its future is ready.
- [ ] `PageFilesTest.aProtectedDocumentIsExtractedProtectedAndNeverAsXopp` fails about 1 in 3 runs alone (6 of 20 on
  the base of `qt/compat-dead`, 2026-10-07): extracting pages of the protected `locked.pdf` reads it with the wrong key
  at times (qpdf: "/Perms field in encryption dictionary doesn't match expected value"). A race on the file's password
  (PdfEncryption) or on the clean copy; find it. Not the dangling file name of `QPDFWriter` (fixed in
  `qt/canvas-rest`): it still fails after that, and the TSan run shows no race in it.

- [ ] `MainWindowTest.markdownTextBoxesAreSelectedAndMoved` segfaulted once after 0.4 s in a full run (2026-10-09,
  right after merging `qt/js-plugins`, which lets Markdown boxes live in the ink's layer); 45 of 45 runs alone and 16 in
  parallel passed. Watch for it; if it returns, run it under the TSan build.
- [ ] Only when a suite is run by hand in one process, never with CTest (2026-12-28, each time, also before the review of
  2026-12): `AdaptiveLayoutTest.sidebarArrowOpensAndCloses` and `sidebarDrawerKeysAndPhoneWidth` (after
  `newIsTheTabStripsPlusWhereThereIsOne`, the arrow's own tool tip shows already and the test's `click` waits for it to
  go), `ToolboxTest.twoTapsOfAFingerOpenTheOptions` (starts with the compass where the setsquare is expected) and
  `ReadingTest.eachModeHasItsOwnTools` after `CopyToolsTest` (the copy tool chosen last is kept in the shared config).
- [x] **`CitationsTest.selectedTextIsSearchedInTheDocumentTheTabsAndTheLibrary`** (stopped the 0.11.1 release): on a
  fast machine (Kubuntu 26.04, Qt 6.10) it failed 3 of 3 alone. The look-up button was clicked while the look-up menu
  still faded out from the entry chosen before, and Qt ignores opening a closing popup. Fixed in the app
  (`AdaptiveMenu.reopen`: such a menu opens once it has closed), not in the test.
Rerun a failure alone before calling it a flake; harden a test by waiting for the state, not for time.

- [ ] The CI repeats a failed test up to twice (`--repeat until-pass:3`): drop it once the suite passes 5× under
  load (infra B2).
- [ ] Failed once each under load, pass alone: (`CitationsTest.selectedTextIsSearchedInTheDocumentTheTabsAndTheLibrary`: fixed, see above)
  (about 1 in 4 under `-j3`), `PhoneChromeTest.presentingWithoutControlsHasTheZenDot`,
  `PhoneChromeTest.theFold7FoldedAndUnfolded`, `AdaptiveLayoutTest.classesSidebarAndControlsAtFiveSizes`,
  `AdaptiveLayoutTest.menusAreSheetsOnPhones`, `AdaptiveLayoutTest.theFloatingToolboxFitsAShortWindow`,
  `SafeAreasKeyboardTest.theFormatBarDocksAboveTheKeyboardAndTheCursorStaysInView`,
  `ColorChooserTest.theHighlighterTakesHighlightColors`,
  `ToolboxAudioTest.recordingIsAFixedToolOfTheRailAndItsPillStaysInSight`,
  `MainWindowTest.theSelectedPdfTextTakesItsHandlesAndActionsAlong`,
  `MainWindowTest.sidebarPagesShowTheirSketchAndGetSharpWhenTheListSlowsDown`,
  `TextPdf.picturesAreCarriedInsideAPdfTextDocument`.
- [ ] `MainWindowTest.postersAndFlashcardsFromTheDialogs` leaves the shared page template at 300×500, so
  `emojiInTheMarkdownEditorBesideThePage` and `emojiAreInTheExportedPdfInColour` fail after it in the same process.
- [ ] Two halves of `xqt-ui-tests` beside each other (each one process, 4 CPUs, 2026-12-28, the state before Typst too):
  `MainWindowTest.labelsInTheMarkdownEditorBesideThePage`, `AdaptiveLayoutTest.sidebarArrowOpensAndCloses` and
  `AdaptiveLayoutTest.theTabOverviewOpensFromTheTabDotsOnAPhone` fail every time after the tests before them;
  `MainWindowTest.fastScrollingComposesFewTilesPerFrameAndShowsPreviews` (with `sidebarPagesShowTheirSketch…`) in 2 of 5
  runs. All pass alone.
- [ ] `Tabs.closingATabDoesNotWaitForQueuedWork` checks a fixed time limit; make it relative to one render's time.
- [ ] `StickerFileTest.thePictureBehindLiesAtTheBottom` fails in the full session run, passes alone (test order).

## Open follow-ups, by area

### Saving and PDFs
- [ ] A crash save while a paste merge is pending: the recovered pasted pages show "PDF background missing".
- [ ] Autosave still runs on the UI thread; a save that drops unused pages reloads the PDF on the UI thread; a paste
  merge runs on the UI thread (about 0.2 s per paste on a 117 MB scan).
- [ ] Thumbnails of just-pasted pages stay white, and their text unsearchable, until the merge is done.
- [ ] Hybrid PDFs: a page deleted in another app; rotated or cropped source PDFs (untested); the round trip in other
  viewers (Acrobat, Preview, Xodo, Drawboard, pdf.js, Okular, Evince: the author, on devices); whether an embedded
  `.xopp` survives saves in other apps.
- [ ] Windows: writing into a PDF renames over it while it may be open elsewhere (retry or `ReplaceFileW`); the
  `.next.pdf` step relies on Linux rename semantics.
- [ ] A message when an incremental save falls back to a full write; a UI to restore the original PDF kept in the
  cache (PDF-only mode).
- [ ] Bookmarks: write the current ones into the outline of a plain PDF export; read back bookmarks changed in other
  PDF apps (today the embedded `.xopp` wins).
- [ ] Version history: compare and play on the timeline's play bar; "Save a copy with history"; pruning if real
  files need it; on a changed page, what was added and removed highlighted (the signatures exist in `VersionDiff`).
- [ ] The library index: a hybrid flag, so same-name `.xopp` + PDF pairs need no qpdf check per listing.

### Library and search
- [ ] Reading positions are keyed by the library's path: a library renamed outside the app starts without them.
- [ ] Dropping a file of a hidden kind says "not a document the library shows" instead of which filter hides it.
- [ ] A `.md` changed by another program is picked up only at the next library refresh; page operations on a
  read-only `.md` still work and saving makes a `.xopp`.
- [ ] Search: a password-protected PDF's text is not searched in the open document (fall back to its own instance);
  `HitPages` still uses poppler's `findOnPage` and library element text includes Markdown source and hidden layers
  (move both to `TextMatch`); every tab reads its PDF text 2 s after opening; the tab overview places hits on the
  first 24 pages only; hit pictures mark `^`/`$`/`'word'` as plain substrings; the search bar shows no sign of fuzzy
  mode; the first fuzzy search of a big document builds its vocabularies on the UI thread (~160 ms for 1,300 pages).
- [ ] Links: a `pdfid=` key for the PDF `/ID` search; drag and drop onto the page; rewriting links in hybrid PDFs and
  `.xoj` files that are not open; link boxes on rotated pages of hybrid PDFs.
- [ ] Tags: renaming a tag across the library, tags of handwriting, editing a `.md`'s front matter from "Tags…".
- [ ] Favourites: remember the chip across starts; a star in the tab overview for annotated PDFs without a path.

### Markdown and text
- [ ] A Markdown box written while recording is not tied to the recording (plain new texts were; since 0.9.0 the text
  tool always writes Markdown).
- [ ] **Vaults** (Obsidian), what is left of it ([obsidian.md](qt/docs/features/obsidian.md)): `[[Note#` offering the headings
  of the note, wiki links of more than 100 bytes, the text of an embedded note in its place.
- [ ] Bookmarks in Markdown: on a continuous page, go to the comment's place; Markdown boxes and flows that start
  after page 1 of a `.xopp`.
- [ ] Find and replace in plain (non-Markdown) text boxes; a phrase across formatting marks ("a **b**").
- [ ] Citations: look-up in the Markdown source panel; `.bib` files.
- [ ] Table column widths can differ per page of a table split over pages.
- [ ] Numbers and references in Markdown, what is left: the numbers in the outline and the chapters, links in a PDF
  exported without notes, `{width=50%}` of a picture, footnotes of several paragraphs, subfigures, the names of
  references from the front matter (pandoc-crossref's `figPrefix`), a table of contents.

### Tools and canvas
- [ ] Pen styles: change the line style or filling of a selection; a fill color for the highlighter.
- [ ] Curtain: QML overlays (selection pill, PDF text knobs, sticky note pill) still show over it.
- [ ] Note space: geometry tools do not move with the slide; PDF pages whose crop box is smaller than their media box
  show the bleed in other viewers.
- [ ] Snip: no link offer in the Markdown panel beside the page; a snip stays on one page.
- [ ] Comments ([comments.md](qt/docs/features/comments.md)), what is left: dragging an area to comment on, a sheet for
  writing on phones, standard PDF comments (`/Highlight` with `/Contents`) for other apps, comments of other apps with
  their authors and replies.
- [ ] Groups: nested groups, groups across layers, sticky notes in a group.
- [ ] Canvas rotation: edge scrolling and pages in the corners at free angles.
- [ ] Touch multi-select: a rectangle in the mode only adds; long press does not toggle.
- [ ] Copy handwriting: no live marking of the words during the sweep; "Copy as text" on the reference's pill.
- [ ] Top bar: dragging out of the "+" catalog onto a bar (a tap places); carrying to the top bar in full screen.
- [ ] Zen: the page number opens the page grid rather than "Go to page".
- [ ] Templates of several pages; previews in the Insert pages / New document dialogs; the sticker picker's search
  by the stickers' text.
- [ ] Audio: the play tool's fading of ink without a recording, a speaker chip on the page itself, "Play from here" in the
  selection pill, a setting for Xournal++'s audio folder.
- [ ] Audio in the replay, what is left: the device check (real audio on desktop and Android).
- [ ] Recordings next to the `.xopp` in `name.audio/`, what is left: ink pasted from another document keeps a
  recording that is not gathered into this one's sidecar (it plays only where it is found); the 0.10.0 recordings in
  the app's folder are not found by saved `.xopp`s (decided: no migration); a sidecar restored from the system's
  trash is restored by the user beside its `.xopp` (they are two trash entries).
- [ ] Dark pages: "print with white pages"; thumbnails turn their pictures dark too.
- [ ] The onboarding tutorial: the author's screenshots and ink in place of the `PLACEHOLDER` quotes of
  `qt/resources/help/tutorial.md`.

### Adaptive UI
- [ ] The bottom sheet keeps Material's rounded corners at the bottom and opens with the grow animation; the Settings
  sheet is its own popup; the Markdown table editor and the small anchored popups (link, page jump, custom width) are
  not adapted; unchecked choices show no box in a sheet.
- [ ] The format bar scrolls below ~680 px on a desktop; the Markdown panel's rows are not smaller on a phone.
- [ ] A list view of the library for phones; the tab menu (rename, reference, share) from the phone's app bar.
- [ ] The emoji button is out of reach while the soft keyboard is open on a phone.

- [ ] A library document whose background reading was stopped partway (the search switched off, the library changed)
  stays marked as tried for the rest of the run, so switching the search off and on again skips it until the next
  start (`LibraryInkJob`; seen by `qt/hwr-always`, not reproduced in a test yet).

### Plotting (after the core plugin block `qt/js-plugins` is merged; the author, 2026-10-09: "do them once we have
the core part done")
- [ ] Polar functions `r(θ)` (parametric `x(t), y(t)` is in the core block).
- [ ] An empty coordinate system: a scaled grid with axes and no function, for students to draw into.
- [ ] Points and value tables: mark `(1, 2)`, or type a small table and get its points, optionally a fitted line.
- [ ] Shading: the area under a curve or between two curves; inequalities like `y > 2x + 1`.
- [ ] The tangent at a point; the derivative as a second curve.
- [ ] Number lines (intervals, marked points) for lower grades.
- [ ] Piecewise functions in a friendly notation.
- [ ] Function families: several values of a parameter drawn at once.

### Calendar pages (a bundled plugin like the plotter, after the core plugin block; the author, 2026-10-09)
- [ ] A dialog with a live preview that generates planning pages from the current date: a **week overview**, a
  **month overview**, the **next 3 months**, or a **whole year** at 1 to 3 months per page (3 at most). The day cell
  is at least 5 mm high and every size is a multiple of 5 mm, laid on the page's 5 mm grid so the lines coincide.
  Week start (Monday/Sunday), ISO week numbers, month and day names in the app's language; the calendar on a layer of
  its own below the writing (so it is not erased by accident), as new pages or on the current page. Later: holidays.

### Built-in stickers (`qt/stickers-builtin`; the author, 2026-10-09; [stickers.md](qt/docs/features/stickers.md), "Built in")
- [ ] The collections, generated, what is left: the author's look at them, and a check on Android that they are
  copied.
- [ ] "Built in" in the sticker picker, what is left: the scopes on a narrow phone sheet.
- [ ] More collections later (the author: "with the option to add more later"), each a list in `generate.py`; names
  in more languages when the app has translations.

### Handwriting
- [ ] Library search for handwriting, what is left: the author's check with real notes; a document opened under
  another spelling of the library's path (a symlink) is still not matched to its index entry.
- [ ] Handwriting at an angle, what is left: the thresholds were tuned on one writer (the benchmark page): measure the
  author's own angled notes (the forms, `hwr-bench`; `HwrRotationBenchmark`) before changing them; at a free angle the
  frame includes the writer's own slope and a line's words can split differently than level; with few strokes a y's
  straight tail may count as a drawing; a column of single letters or digits can pass for a line written downwards;
  poppler splits words at a free angle into letters ("K a l m a n"; 90° is fine); a level or 90° line turned by the
  lasso is read again.
- [ ] The bundled handwriting model (`crnn-de-en`, ONNX Runtime 1.30.0 in every package), what is left: the first
  runs of `xqt-release.yml`, `xqt-windows.yml`, `xqt-macos.yml` and `xqt-android.yml` with it (their `--hwr-info`
  smoke tests); the device checks (handwriting-search.md, "On the device": Android's first start copying the model,
  dlopen by name; macOS and Windows). The APK keeps its native libraries uncompressed (the author, 2026-10-08: less
  space on the phone and fast updates over 20 MB less download; `QT_ANDROID_LEGACY_PACKAGING` if that changes).
- [ ] Later, if package size matters: a minimal ONNX Runtime build with only the operators the model uses (the full
  Android library is 33 MB; a reduced build is often a few MB), built in the CI per platform and redone when the
  model's operators change. Microsoft's ORT builds are 16 KB page aligned (checked for the Android AAR).
- [ ] The text layer in plain "Export as PDF".
- [ ] If the power the handwriting search takes becomes a problem (the author, 2026-10-13: then it is fixed), revisit
  reading the library on battery: the power source per platform (Linux `/sys/class/power_supply`, Windows
  `GetSystemPowerStatus`, Android `BatteryManager`, macOS IOKit; the Linux and Windows checks are in git before
  `qt/hwr-always`).
- [?] **Text or drawing, and writing of any size** (the author is unsure how stable a size-aware layout would be;
  nothing changed yet). Today `InkLayout` calls a stroke a drawing when it is filled, taller than 2.5 times the
  page's letter height, or long and straight: big writing (headlines) is dropped, and curvy letter-sized drawings
  (circles around words, sketches, hatching, formulas) are read as text, their nonsense readings kept as weak
  candidates (the text layer's MIN_CONF keeps them out of PDFs; the in-app search takes readings from 5 %). The robust
  direction: geometry only proposes lines at their own scale, the small CTC model (about 35 ms a line) reads them,
  and its confidence accepts or rejects them. First a labelled set of real pages (diagrams with labels, headlines,
  margin notes, formulas: "text here / drawing here", a dozen of the author's pages) to measure text found and
  nonsense admitted; without it no change.
- [ ] Later, if reading speed matters: **static int8 quantization** of the CTC model. The export quantizes
  dynamically, so only the LSTMs and the output layer are int8 (`DynamicQuantizeLSTM`, `MatMulInteger`) and the six
  convolutions stay fp32: int8 is 6-14 % faster than fp32 on an AVX2 CPU without VNNI (measured on a Zen+, the German
  CTC: 30 against 34 ms for a 400 px line on 2 threads) and 2.5 times smaller, with the same accuracy. Static
  quantization (QDQ with a calibration set) would make the convolutions int8 too, which VNNI desktops (Intel Alder
  Lake+, AMD Zen 4+) and ARM's dot product and i8mm (Apple M, Snapdragon, phones) run much faster; check it with
  `evaluate.py` on the test sets.
- [ ] CTC word boxes: measure again on a larger real hand (only 13 distinct lines differed in test/files:
  `CtcTest.wordBoxesOfRealInk` with `XQT_HWR_BOXES_FILES`).
- [ ] `qt/hwr-bench`, what is left: run both on the forms block's real PDFs and filled forms (only synthetic forms
  and the benchmark page's line in turned boxes so far); what the rotation benchmark shows
  (`FormTest.theBuiltInModelReadsRealInkInTurnedBoxes`, 2026-10-08): at ±90° the layout takes a piece of the line as
  level (2 lines, one at 0°), at 15° the line falls apart into 6 level lines, 180° is read as level (nonsense).
- [ ] `qt/hwr-userdata` (later): a dataset of the user's own hand made in the app, for fine-tuning.
- [ ] `qt/hwr-forms`, what is left: fill one on the device and time it (15 pages came out longer than the plan's 8 to
  10); the app side (`hwr-form`, `hwr-bench`) must read the manifest's new optional `in` (DESIGN.md).

### Platforms
- [ ] Android ([roadmap](qt/docs/development/android-roadmap.md)): some texts miss “ and — (probably the symbol
  fallback font); the tab strip does not scroll to the current tab after a reload; a Recent card drawn while access
  was missing stays blank; Google Play needs another way than `MANAGE_EXTERNAL_STORAGE`; SD cards as a home; the
  share sheet for a shared zip (today "Save a copy…"); exporting pictures into a `content://` folder; no zip password
  (Android's libzip has no crypto); after the move on the Fold 7, switch to the release-signed APK.
- [ ] Windows ([roadmap](qt/docs/development/windows-roadmap.md)): a pressure calibration in Settings → Pen; an
  update check in the app (the installer updates silently already); signing the installer and the program; the
  author's `qt/windows-feel` on the Surface.
- [ ] Platform builds run only at release: a weekly `schedule:` or a `master-qt` push filter (infra §8).

## Not started (decide before building)

- [ ] **Collections** (`qt/collections`): marked text, snips and handwriting sent as movable cards into one PDF, each with
  a link to its place. The design, agreed with the author: [qt/research/collections.md](qt/research/collections.md).
  Built: step 1, links that lead to a part of a page ([links.md](qt/docs/features/links.md)); step 2, the card
  ([collections.md](qt/docs/features/collections.md)), which nothing makes yet. Left: sending text, the active collection's tab, undo over both documents, snips and the other marks, Tidy up.
- [ ] **Collaboration with people and agents** (E2E-encrypted, peer to peer; agents through MCP): research in
  [qt/research/collaboration.md](qt/research/collaboration.md) (2026-10-05, restored; possibly outdated). Its
  permission-checked operations layer is being built with the plugins (`qt/js-plugins`, ADR 0008), so plugins and
  collaboration share one checked path for changes to a document.
- [ ] **Typst**, what is left after the first version ([typst.md](qt/docs/features/typst.md); Linux, the library built by
  hand):
  - the library in the packages (`.deb`, AppImage) and a CI job that builds and tests it (its proposal is in typst.md,
    "Decisions for the author"); then Windows, macOS, Android;
  - `@preview` packages (from the internet, or a folder of them); completion and help while typing;
  - the first page as a card's cover in the library; notes on the pages; "Save as";
  - a tab undocked into another window keeps its undo history;
  - a live preview drawn by Typst itself, for pages that follow each key (the PDF only for selection, search, links,
    export and review); the plan, its risks and the measurements are in typst.md, "Later: pages drawn by Typst".
- [ ] More from Rust, now that it is in the build: the author's shortlist (`.bib` with a references table, Loro, iroh,
  Harper, ocrs) in [rust-features.md](qt/research/typst/rust-features.md).

- [ ] Forms (only on PDFs that have fields) and a "My signature" stamp; cryptographic signing (backlog).
- [ ] OCR (Tesseract): photo import with cropping, a text layer in PDFs; never automatic.
- [ ] Selected elements in autosave and crash saves (upstream holds them in the selection while it exists).
- [ ] Touch-sized selection handles of upstream's tools in touch mode.
- [ ] A visual text diff between PDF versions.
- [ ] EPUB and CBZ as documents (only with MuPDF).
- The ideas the author did not choose in the round of 2026-10-04 (A3–A9, A15, B1–B8): see
  [qt/docs/history/README.md](qt/docs/history/README.md), "Where the old notes went".
