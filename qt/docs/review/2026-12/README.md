# The review of 2026-12

The author (2026-12-28): "launch a review of the codebase with the goal of cleanup and potential refactor … I think we
may have generated some slop in code or UI/UX with the latest blocks which may need a review in the end with
streamlining for next agent tasks."

What was read: the round of [handoff-2027-01.md](../../agents/handoff-2027-01.md) (documents, input feel, the library's
sidebar, Markdown writing, tool sets by mode, to-do lists, memos, the Recordings tab) and what it touches; the UI in
pictures at 1280 × 800 and 412 × 915. Small and safe things were fixed at once (below). The rest are proposals: each can
be taken up alone, none has been started.

**In one line:** the new features hold together and are tested. They were written side by side, so each had its own copy
of the same small parts (paths, row lists, fields, empty pages, test helpers); those are shared now. What slows the work
down is older: `AppController`, two very large test files, and lists of files kept by hand.

## Fixed (one commit each)

Bugs:

| Commit | What was wrong |
| --- | --- |
| Read only: the keys of the clipboard and of a selection change nothing either | Ctrl+V, Ctrl+X, Delete and Ctrl+G changed a document in read-only mode |
| The emergency save looks at no document that is gone | the crash handler kept pointers to closed documents (`RecoveryTest` crashed at times) |
| The To-dos view opens at its lists | it opened scrolled down, past the lists |
| A to-do linked to two documents names the other one | the row was not redrawn when only its links changed |
| A to-do being written stays the one it is when rows come above it | the field and the drag kept a row number, and wrote into another to-do after a change from outside |
| A memo's text is not changed as a to-do list | a change to a memo's note threw away the to-dos' Undo |
| Tags takes the "Only in …" chip the other pages have | "No tags match" and the chip were missing at the library's top |
| A sidebar tab that appears leaves the other tabs' buttons alone | the first bookmark or recording made every tab button anew, also the one being pressed |
| The UI audit runs again, and shows the library's new pages | the audit crashed before its first picture |
| UI tests after another one in the same process have their image workers | no covers, thumbnails or annotations after the first test of a run by hand |

Cleanups:

| Commit | What there is one of now |
| --- | --- |
| The lists that are read again and again share how they tell what changed | `shell/RowListModel.h` (the tree, to-do lists, memos) |
| One place turns a path into Qt's text and back | `shell/Paths.h` (`qstr`, `toPath`, `isWithin`; 17 files) |
| A page of the library with nothing in it looks the same everywhere | `EmptyPage.qml` |
| A to-do and a memo are written in the same field | `InlineField.qml` |
| A due date says itself what it is called | `DueLabel.qml` |
| The Memos page is laid out as the other pages; The documents' to-dos stand as the lists above them | margins, icons, row sizes |
| The sidebar's panels say once where they are | `PageSidebar.qml` (`panels`) |
| The UI tests share how they walk, resize and point | `UiFixture` (`walk`, `sceneRect`, `onPage`, `resize`) |

## Proposals, by value

Sizes: small = up to half a day of an agent's work, medium = one block, large = several blocks.

### 1. Feature objects out of `AppController` (large, in steps; medium risk)

`qt/src/app/AppController.h` has 2,182 lines, 168 `Q_PROPERTY` and 303 `Q_INVOKABLE`; its `.cpp` 5,357. Every block
edits both, so blocks collide there, and a change of the header rebuilds about 97 objects (722 s of CPU, measured with
4 cores: 2 min 40 s for `xqt-shell-tests` alone). `app.audio`, `app.library` and `app.timeline` show the way. Take one feature per
commit, the ones the last blocks grew first: to-dos and memos (`changeTodoList`, `changeLibraryNote`, the to-do Undo),
then bookmarks and tags, then the per-document properties of TODO.md ("What the merged blocks left"). Each step: a class
of its own, held by pointer and forward-declared, the QML names changed with it (`QmlApiTest` finds those forgotten).
Rule from now on: a new feature gets its own object, not new members of `AppController`.

### 2. Split the largest UI test files (small to medium; low risk)

`qt/tests/ui/MainWindowTest.cpp` has 11,376 lines and compiles for 90 s after any change to it or to `AppController.h`;
`AdaptiveLayoutTest.cpp` 3,827, `ToolboxTest.cpp` 3,057. Split by the suites inside (`HomeScreenTest`,
`HomeScreenMarkdownTest`, `RenameTest`, `PhoneChromeTest`, …). Moves only: suite and test names stay, so CTest's list
before and after must be the same. No other branch should be open on these files meanwhile.

### 3. A precompiled header for the fast build (small; low risk)

The smallest file that includes `AppController.h` takes about 4.7 s, nearly all of it headers. A precompiled header of Qt
and the standard library for `xqt-shell`, `xqt-quick` and the tests, only with `XQT_FAST_DEV`, so that the release build
still finds missing includes. ccache needs `sloppiness = pch_defines,time_macros` for it (say so
in building.md, and set it in the cloud container). Measure before and after; drop it if a full rebuild does not get clearly faster.

### 4. Work on the UI thread (three small ones; low to medium risk)

- `AudioControl::hasRecordings()` (from `PageSidebar.qml`, 400 ms after each change) walks every page under the
  document's lock; the longest walk is for a document *without* recordings, the usual one. Keep the answer per page
  revision (`DocumentSession::pageStamps`), as `AnnotationsModel` does.
- `MemosModel` and `TodoListsModel` look at their folders each second while shown (`poll`, 1000 ms). Fine on a disk;
  measure on Android's storage, then move it to a worker, or use `QFileSystemWatcher` where it works.
- `MarkdownPictures::writeChanged` (`qt/src/canvas/MarkdownPictures.cpp`) decodes, changes and encodes a picture on the UI
  thread: a photo from a phone can stop the window for a moment. Move it to a worker with the picture kept until it is done.

### 5. One table of icons for the kinds of files (small; low risk; changes what is seen)

`LibrarySidebar.qml` (`iconOf`) and `QuickSwitcher.qml` each choose an icon for a kind of file, and differ for text files
and PDFs. One function (in C++, a role of both models) and one icon for each kind. The author chooses which.

### 6. Buttons shaped as pills (small; low risk)

`Choice`, `FolderOnlyChip` and "Unfold all" each draw their own rounded button with its own pressed and focus colours. One
`Chip.qml` with `checked` and an icon. The same block can put the held tooltip of `LibrarySidebar.qml`'s rows (written
twice there) into one component.

### 7. Small points of the UI, for the author to decide (small each)

- "Only in this folder" is greyed at the library's top. The author's rule elsewhere is to hide what cannot be used.
- The recordings dialog closes by ✕ and by "Close"; one is enough.
- The folders `Memos`, `To-dos` and `Stickers` stand in the folder tree as ordinary folders beside the sections of the same
  names. A tap could open the section's page, or they could be left out of the tree.
- On a phone, the round "+" covers the count of the last group at the bottom of a page.
- Rows of the Memos page cannot be reached with the keyboard; those of the To-dos page can.
- "Today" of a due date stays until the page is read again, also past midnight.
- A memo renamed while it plays loses its "playing" mark (the sound goes on).

### 8. Little things in the code (small; low risk)

- `HomeView.qml`'s `page` is a number from 0 to 5; names, as the document sidebar's `mode` has, would be readable.
- `MemosModel::known` forgets a deleted memo only when the page is left; its loop over a folder can throw if the folder
  goes away meanwhile (`directory_iterator::increment(ec)` does not).
- `RowListModel` keeps the equal rows at the head and the tail and replaces the block between: enough for one change at a
  time. Two changes far apart make the rows between them anew.
- The icons `xqt-indent`, `xqt-outdent`, `xqt-menu` and `xqt-text-mode` are not used by the app. Kept: a plugin may name them.
- New files are listed by hand in `qt/cmake/XqtApp.cmake` (QML, sources, tests). A forgotten test file fails nothing: it is
  just never run. A check that every `qt/tests/**/*Test.cpp` is named in `qt/cmake` would do (today all are).

## One sidebar for the library and the document? (not started: the author decides)

**How it is.** The *content* is shared already: `LibrarySidebar.qml` is shown by `LibraryDrawer.qml` beside the library's
grid, and by `PageSidebar.qml` as the Library tab beside a document (`inDocument`). The *frame* exists twice: two
places, widths, ways to hide it (`librarySidebar`, `sidebar` in the layout choices), drawers and swipes; two
`LibraryTreeModel` and two `LibraryCounts` that read the same library. And two things differ on purpose: a folder opens
in the grid at home but unfolds beside a document; the marked row is the grid's folder or the open file.

**What it would take.**
1. One frame in `Main.qml`, outside the home screen and the document, that has the edge, the arrow, the drawer and its
   swipe, one width and one shown/hidden choice per size class (`ChromeLayout.qml` has nearly all of it for the document).
2. In it the library as one tab, and the document's tabs (pages, layers, contents, …) only while a document is shown.
3. The home screen's header and the insets of `HomeView.qml` following that frame.
4. A rule for changing between home and a document: which tab is shown, and whether a sidebar closed in one is closed in
   the other. This is the real question, and the author's.

**What it would remove.** `LibraryDrawer.qml` (128 lines), one tree model and one set of counts, `librarySidebar` as a
choice of its own, the `inDocument` branches (6 places) and part of the drawer handling. About 200 to 300 lines: not
the reason to do it.

**Size and risk.** Large, medium risk: the phone's drawers, the back gesture and the swipe, `SidebarTest`,
`SidebarMenusTest`, `AdaptiveLayoutTest`, `PhoneChromeTest`.

**Recommendation.** Do it only if the author wants the sidebar to *stay the same* while going between library and
document; that is what a user would gain. A first step worth having either way (small): one `LibraryTreeModel` and one
`LibraryCounts` per window, so that the unfolded folders are the same in both places.
