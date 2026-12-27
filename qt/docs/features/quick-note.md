# Quick note

One action makes a note to write on at once, as Apple's Quick Note, OneNote's quick notes and Obsidian's daily notes
do.

## What it makes

Settings → Documents → **Quick note** (`quickNote` in the `xournalQt` part of the settings):

- **A new note** (`note`, the default): a new document in the library's folder `Inbox/`, named by the date and time,
  `2026-10-04 21-30.xopp`, or `2026-10-04 21-30.pdf` (a PDF with notes) when documents are kept as PDF files
  (Settings → Documents → Keep documents as; the same rule as New document). A second note in the same minute is
  `2026-10-04 21-30 (2)`. It is saved at once, opens in a new tab, and the pen is taken (the toolbox's pen used last;
  a pen in hand stays).
- **A line in today's Markdown note** (`daily`): `- 21:30 ` is added at the end of `Inbox/2026-10-04.md` (after a line
  break when the file does not end with one), which opens with the cursor after the time. When that note is open in a
  tab already, the line goes into the open text (one undo step; its unsaved changes stay); otherwise into the file
  on disk, so it is there however the app ends.

`Inbox/` has a fixed English name (as `Stickers/`), at the top of the library, and is made on first use. Names by
date sort in order. Without a library (an off-screen run, or none chosen yet on Android) a quick note is a new
document, not saved yet.

## Where

| Where | How |
| --- | --- |
| Home screen | not there (2026-12-17): the library's new tile makes a note in the folder shown (library.md, "The new tile"), so a second "new note" beside it was one too many. The keys work there too. |
| A document | ⋮ → Document → Quick note (`documentQuickNoteItem` in `moreDocumentMenu`), in every chrome (full, compact, phone). Not at the top of ⋮ (it keeps to 10 entries there), not in the toolbox or the command bar's buttons. |
| Keys | **Ctrl+Alt+N** (`quickNote` in `ShortcutsModel`, listed in the shortcut sheet, changeable in Settings) |
| Command line | `xournal-qt --quick-note` (with files: they open first). With the app running, the request goes to it through `SingleInstance` as the entry `--quick-note` after the files (never an absolute path), and the window comes to the front. |
| Linux desktop | the right-click menu of the app's launcher or task-manager entry: the `.desktop` file's action `QuickNote` runs `xournal-qt --quick-note` |
| Android | a launcher shortcut (long press on the icon → Quick note; `res/xml/shortcuts.xml`). Its intent (`org.xournalqt.app.QUICK_NOTE`) reaches the native side with the incoming files as the entry `xournal-qt:quick-note`, at start and while the app runs. |

## New memo, new to-do

The same ways from outside the app start a memo ([audio.md](audio.md), "Memos") and a to-do ([todos.md](todos.md), "The
lists"), always at the top of the library: `--new-memo` and `--new-todo`, the actions of the `.desktop` file, and the
launcher's shortcuts on Android.

## Code

- `AppController::quickNote()` / `quickNoteAt(when)` (`qt/src/app/AppQuickNote.cpp`); `createDocumentAt(path)` is the
  part of `createDocument` that saves a new document as a given file.
- `AppController::quickActions()` names what can be asked for from outside, `quickAction(name)` does it.
  `SingleInstance::actionRequested(name)` brings it from another start of the app; `main.cpp` adds the options.
- Android: `XournalActivity.ACTIONS`, `xqt::android::ACTION`.
- Tests: `qt/tests/shell/QuickNoteTest.cpp` (names, formats, the daily file, the hand-over through `SingleInstance`),
  `qt/tests/ui/QuickNoteTest.cpp` (the home button and "+", Ctrl+Alt+N, ⋮, the daily note's cursor).

## On the device

What only a real device, screen or another app can show; walked before a release from the [device checklist](../testing/device-checklist.md).

- [ ] Linux: the launcher's right-click "Quick note" (the `.deb` and the AppImage).
- [ ] Android: the launcher's "Quick note" shortcut (long press on the icon, also dragged to the home screen).
