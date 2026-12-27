# Handoff: the round after P1 (written 2026-12-27)

The author sorted a second list of notes into clusters and picked 21 points for the next round. This page gives
each point to a **block** (a branch `qt/<block>`, its own worktree, one agent, see
[block-brief.md](block-brief.md)). It records the design the author agreed to, and it separates the blocks a cloud
session can do from the work that needs the author's laptop with the Android phone attached.

**Before any session starts:** `master-qt` on GitHub must include the P1 work and the upstream merge of 2026-12
(local commit `4641006d5`, "Merge branch 'qt/upstream-2026-12' into qt/toolbar-p1"). Cloud sessions clone from
GitHub; if `git log origin/master-qt` doesn't show that merge, stop and ask the author to push.

**For every block agent:** read `AGENTS.md`, `VISION.md`, [block-brief.md](block-brief.md), then your block's
section below and the feature docs it names. Branch from `master-qt`. One feature, one commit. Decide obvious things
yourself; put real decisions for the author under "Decisions for the author" in your report, with the conservative
choice made. The author's rules that hold in every block:

- **One way to do things.** No second entry for an action that already has a place (no ⋮ item repeating a bar
  button). If a new place replaces an old one, the old one goes.
- **Keep one A4 page visible** on a tablet and a laptop; new chrome must not squeeze the page.
- **Read only means the document can't change.** Nothing that edits (pens, markers, highlighters, text) works or
  shows in read-only mode.
- Touch and pen: the first tap of a tool acts at once; two taps within `Toolbox.doubleTapMs` (350 ms) open its
  options; commands with options wait for the second tap (`commandTap` in `Toolbox.qml`). Keep this consistent in
  anything new on the tool bar.

## The blocks at a glance

| Block | Where | Size | Depends on |
| --- | --- | --- | --- |
| A `qt/input-feel` | cloud, then laptop for the touchpad | small | none |
| B `qt/sidebar` | cloud | large | none |
| C `qt/capture` (memos, to-dos) | cloud, then phone for recording | large | B merged (its sidebar sections) |
| D `qt/markdown-writing` | cloud | large | none; read the `typst` branch first |
| E `qt/mode-toolsets` | cloud | medium | none |
| F `qt/documents-p2` | cloud | small | none |
| G `qt/recordings-sidebar` | cloud | small | none; touches `PageSidebar.qml` like B |
| L1–L3 | the author's laptop, phone attached | | after the cloud blocks |

A, B, D, E and F can run at the same time. C starts once B is merged. G is small and can go any time, but merge it
before or after B, not alongside it (both add a tab to the document's left sidebar).

---

## A. `qt/input-feel`: scrolling and a constant pen

1. **Touchpad glide ("momentum scrolling on trackpad not working").** The code exists: `CanvasInput.cpp`, the
   `Qt::ScrollEnd` case (about line 1864) continues with the recent velocity. On the author's laptop (Kubuntu 26.04,
   Plasma, Qt 6.10, probably Wayland) the canvas stops dead when the fingers lift. Find out why: whether the
   platform sends `ScrollBegin/Update/End` phases at all (libinput on Wayland does; on X11 it may not), whether
   `wheelSamples` has enough samples, whether the 60 ms window is too strict. Add a log switch (`XQT_LOG_INPUT`
   exists) that prints the phases and deltas, so the author can run it and send the output. Test with synthetic
   `QWheelEvent`s of each phase. Also check the library grid and the page grid scroll with glide (they're Flickables).
   The real feel needs the laptop: list it under "On the device".
2. **Touch scrolling locks to one axis.** A finger drag that starts mostly vertical scrolls only vertically, like a
   phone, until the finger lifts; the same sideways. Only when the drag starts clearly diagonal (between about 30°
   and 60°), or the view is zoomed so the page is wider than the screen and the drag is sideways, does it move
   freely. Pinch is unaffected. Canvas, page grid, library grid. Tests with synthetic touch sequences.
3. **A pen with constant width.** Today pressure is one global setting (`SettingsPen.qml`,
   `pressureSensitivity`). Add a per-pen choice in the pen's editor: "Pressure changes the width" on or off, stored
   with the tool entry. Off draws every point at the set width. The global setting stays as the default for new pens.

## B. `qt/sidebar`: a library sidebar like Apple Notes or Noteful

The author's picks: the library sidebar, the same inside a document, the documents / all-files switch, a fast
switcher, and the old P1 point "overflowing entries of the left sidebar's menus". The author saw a clickable mockup
of this and agreed; the sketch below is the same.

```
┌ My notes ▾ ─────────────────┐   the library switcher (LibrarySwitch.qml's menu, moved here)
│ ◷ Recent                 12 │
│ # Tags                    5 │
│ ☑ To-dos            7 open │   block C fills these two
│ ◉ Memos                   3 │
│ ✦ Stickers                  │   the library's Stickers/ folder
│ Folders     [Folders|Files] │   the switch: documents only / everything on disk
│ ▾ Lectures                  │
│   ▾ Mechanics               │
│       Week 01.xopp          │
│ ▸ Projects                  │
└─────────────────────────────┘
```

0. **First commit, the old bug:** find and fix the overflowing entries in the left sidebar's menus (TODO.md, P1:
   "find which, at which width"). Look at every menu of `PageSidebar.qml` and the library's menus at 360, 412, 768
   and 1280 px, in English and German. A UI test that checks no entry is wider than its menu.
1. **The sidebar in the library tab.** It slides in from the left (a button at the start of the library's header; a
   swipe from the left edge on touch; it stays open on wide windows if the author leaves it open). Sections: Recent,
   Tags, To-dos, Memos, Stickers, then Folders. **A folder clicked there opens in the library grid** (the sidebar
   navigates, the grid shows); the tree follows the grid when the grid moves (crumbs, a folder card opened).
2. **The Folders | Files switch.** Folders: folders and the documents the library shows today. Files: everything on
   disk in that folder, other files greyed a little; a tap on one opens it with the system's app (as the library
   already does for files it can't open). The choice is remembered per library. In Files mode the grid shows the
   same set.
3. **The sidebar inside a document.** The document's left sidebar (`PageSidebar.qml`: pages, contents, ...) gets a
   **Library** tab with the same sidebar. There **a folder opens in the sidebar** and the page stays; each folder row
   has an "Open in library ›" at its end, which switches to the library tab at that folder. A document tapped there
   opens as a tab.
4. **The fast switcher.** One key (Ctrl+P on desktop; on touch, the library switcher's own entry) opens a search box
   over open tabs first, then recent files, then every document of every library (the library index has them), then
   the libraries themselves. Arrow keys and Enter; typing filters by name and folder. Choosing a library switches to
   it. On a phone it's a sheet.

**Mind:** the phone (412 px): the sidebar is a drawer over the page, closed by default. Don't let it push the page
narrower than one A4 page on a tablet. Keep `objectName`s for tests on every row type.

## C. `qt/capture`: audio memos and to-do lists as library files

Starts after B is merged (it fills B's To-dos and Memos sections). The author's design (2026-12-27):

- **Folders like `Stickers/`:** `Memos/` and `To-dos/` at the library root or in any subfolder, visible to file
  managers and sync apps, fixed English names (as `Stickers/`; see [stickers.md](../features/stickers.md)).
- **Audio memos:** a recording without a page. File name: the date and time it was started (`2026-12-27 15.40`,
  with the extension the recorder writes today, see [audio.md](../features/audio.md)). Renaming is renaming the
  file. Links to documents or pages, and a short text, go into a Markdown file of the same name beside it
  (`2026-12-27 15.40.md`), made only when the first link or text is added. A list like Samsung's voice memos: newest
  first, play, rename, link, delete.
- **To-do lists, top-down:** **one file per folder**, `To-dos/To-dos.md`, with `##` section headers as the lists and
  `- [ ]` task lines (the author: one file with sections by default; more files later only with a good use case).
  Links are normal Markdown links to a document or a page (use the link format of [links.md](../features/links.md)).
  The To-dos view ([todos.md](../features/todos.md)) becomes a list you write in: add a task, tick it, link it,
  move it between sections. Task lines written inside documents are still gathered, as today, shown below the
  lists or in their own section ("In documents").
- **Gathered recursively, as a tree that mirrors the folders.** The library index already reads task lines from
  Markdown files and walks subfolders. At the library root the views show every `Memos/` and `To-dos/` of the
  library grouped by the folder they're in; inside a folder only that folder's and those below it.
- **New memo** and **new to-do** are the "+" of their sections in the sidebar, and on Android a launcher shortcut
  (the existing shortcut mechanism of quick note: [quick-note.md](../features/quick-note.md)).

Recording works in offscreen tests through the existing stand-in for the audio backend (see `AudioControl` and
`qt/src/audio/README.md`); the real microphone on the
phone is L3.

## D. `qt/markdown-writing`: Markdown that can carry a paper

The author's picks: text size and colour in the top bar, a small HTML set, Pandoc-style cross-references,
images in Markdown. **Read first:** the branch `typst` on GitHub (`git fetch origin typst`): `qt/research/typst/`
(README.md and rust-features.md). It's research only; don't merge it. What matters here: the author wants
citations as `[@key]` (Pandoc's way) with a `.bib` for the library and one per document (decided 2026-12-27), and
maybe Typst later. So every syntax added now must be **Pandoc's**, so files stay portable and a later Typst or
`.bib` feature can read them. No Rust in this block.

1. **Text size and colour in the top bar** for Markdown documents and text boxes: the size steps of the editor and
   the colours of the palette, applied to the selection (Markdown: as the existing span syntax the editor uses for
   colour, see [md-editor.md](../features/md-editor.md); add it if none exists, as `<span style>`, which item 2
   allows).
2. **A small HTML set**, rendered and kept on save: `<figure>`/`<figcaption>` (image captions), `<span
   style="color/font-size">`, `<sub>`, `<sup>`, `<mark>`, `<u>`, `<br>`, `<details>`/`<summary>`. Everything else
   shows as text, as today. Sanitised: no scripts, no event attributes, no remote URLs loaded.
3. **Cross-references as in pandoc-crossref:** headings numbered on request (`numbersections: true` in the front
   matter), labels `{#sec:intro}`, `{#fig:gear}` on an image, `{#eq:balance}` after `$$...$$`, `{#tbl:x}` on a
   table caption; references `@fig:gear`, `[@sec:intro]`; footnotes `[^1]` with their text at the end. Internal
   links `[text](#sec:intro)` jump. The editor offers labels after `@` (as the citations feature offers papers).
   Export to PDF and Markdown keeps them.
4. **Images in Markdown:** the context menu of an image gets Copy path, Open with (the system's editor), Show in
   file manager / library, and basic edits in the app: crop, rotate, resize, saved as a new file beside the old one
   (the original kept), the link updated through undo.

## E. `qt/mode-toolsets`: tools per mode

The author's picks: tool sets per mode, read-only full screen for Markdown, a smaller tool bar on narrow screens.
The mode switcher exists (ink, text on the page, read only: `win.modes.docMode`, `DocModeButton.qml`,
[zen.md](../features/zen.md)).

1. **Hide, don't grey out.** Each mode has its own tool bar arrangement (stored like today's, one per mode, with
   defaults), and switching modes fades the bar over to the other set. Defaults:
   - **Ink:** as now.
   - **Text on the page:** the text tools (bold, italic, headings, lists, link, image, text size and colour from D
     if merged) where the pens are; no pens.
   - **Read only:** pan, PDF text selection, search, bookmarks, zoom, present. **No markers or highlighters** (the
     author: read only must not modify the document; markers only in edit mode).
2. **Remove the second way back.** Today choosing a writing tool ends read-only mode (`ViewModes.onToolChanged`).
   With pens hidden in read-only, that path goes; the mode switcher is the one way back. Keys that pick a
   writing tool do nothing in read-only, with a short toast naming the mode switcher.
3. **Read-only full screen for Markdown files.** Check what the mode switcher does for a `.md` file today
   (`docModeOffered`); read-only must work there too, with Zen and full screen.
4. **A smaller tool bar on narrow screens** (phones held sideways, small windows): smaller cells and spacing below a
   width, never below 40 px touch targets. Look at [adaptive-layout.md](../features/adaptive-layout.md) first.

## F. `qt/documents-p2`: adding pages and keeping files

1. **"Add page" asks which page.** Today it repeats the current page's background. The second tap (or the ◢)
   already opens its options; make the first tap open a small choice: same as this page, blank, lined, squared,
   dotted, a template ([templates.md](../features/templates.md)), with "use this from now on for this document".
   The choice is stored in the document (or its sidecar, whichever the templates feature uses), so a later "Add
   page" adds that page at once. Keep the first tap instant once a default is set.
2. **Always copy opened files into the library.** A setting under Documents: "Copy files I open into the library"
   (Android does it today). **Off on desktop by default** (the author didn't decide; that's the conservative
   choice; ask in the report). On: a file opened from outside the library is copied into the default library's
   `Imported/` folder before opening, and the tab shows the copy.

## G. `qt/recordings-sidebar`

The document's left sidebar (`PageSidebar.qml`) gets a **Recordings** tab: every recording of the document with
its start time, length and the pages it touched; a tap plays from its start. Pages that have audio get a small
speaker mark in the page list and the page grid. TODO.md, "Audio", has the related open points ("a speaker chip on
pages", "Play from here"): close what this covers.

---

## On the author's laptop, with the phone attached

These need hardware or an account a cloud session doesn't have. Do them in one local session after the cloud blocks
are merged and the author has pushed.

- **L1. Android: the blank space at the end of the top bar** (TODO.md, P1). Needs the Galaxy Fold 7 over adb.
  Build with `qt/scripts/android-build.sh` (it uses half the cores and caps memory, so other sessions
  keep working). Reproduce, add a log switch if the cause isn't obvious, fix, test on both screens of the Fold.
- **L2. Device pass over the P1 work and the new blocks:** the double-tap timing (350 ms) and the corner taps by
  finger, the phone's page pill with the mode switcher, the Zen dot at the right, the commands that wait for a
  second tap (Image, Sticker), touch axis lock (A), the drawer sidebar (B), memos recording with the real
  microphone (C). Each feature doc's "On the device" lists its checks; collect results in
  [device-checklist.md](../testing/device-checklist.md).
- **L3. The touchpad glide (A.1) on the laptop itself:** run with the log switch, send the output, tune.
- **Pushing:** check that `git push` works on the laptop before relying on it; if it doesn't, the author pushes.

## Not picked this round (kept in TODO.md, "Noted, not picked for 2027-01")

Citations beyond cross-references (the `.bib` table waits for the Rust decision on the `typst` branch), drawings
inside text documents, the desktop note-taking check (PDF beside Markdown), faster startup, quick notes on Android,
iOS, the pen SDKs, Android printing, publishing, the dreamer features (a mechanical design demo, an agent asking
about it, what would make the app a thinking powerhouse).
