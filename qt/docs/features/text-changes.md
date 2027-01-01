# What was changed in a text

A text in the [source editor](source-editor.md) (Typst, the source of a `.md`, `.txt`, code) shows where it was changed, since it
was **saved** last and since it was **committed** ([git](git.md)) or, in no repository, **opened**, and what was there before. It needs no
version control: without it the file is compared with itself. Markdown written beside a page has no file of its own, and no marks.

## The bars beside the text
- **Orange**: not saved yet. **Green**: saved, but not committed: other than in the last commit, also where it was changed before it was
  opened here. For a text that is in no commit (no repository, or a new file) green is what is other than when it was opened. A **bar** is for lines changed or added, a **wedge**
  between two lines for lines that were removed there. A change taken back by hand has no bar any more.
- At the right edge of a text that scrolls, ticks in the same colours show where in the whole text the changes are.
- Below the text: `● +12 −3`, the lines added and removed since it was saved; with everything saved, since the last commit (or since it was opened). A tap shows all
  changes.
- The repository is the one the file is in, also outside the library or in a folder of it. The last commit is read when the text is opened, after
  saving, after what git does in the app, and when the app comes back to the front (a commit made in a terminal). Other line ends are no change.
- "Opened" is when the document was opened in this window; it ends when its tab is closed. If another program writes the file and it is
  read again, that is a change since opening, as it is saved.

## A change at its place
A click on a bar (with a finger: anywhere on the numbers of a changed line), or Alt+F3, shows the old lines in red and the new
ones in green below them, the words that differ marked. From there: undo this change, copy the old text, to the change before or
after, all changes. The keys stay in the text, writing goes on, and the change shown follows. Escape, a second click on the bar or one
elsewhere closes it.

Undoing a change puts the old lines back. That is a change of the text like typing, one step for Ctrl+Z.

## All changes
Ctrl+Alt+D, or the tap below the text. It lies over the text and is for reading; writing is done in the text.

- **Not saved yet** or **Since opening**, each with its number of changes. It begins with the first, if there are any, at the change nearest to
  the cursor. For a text that is in a commit also **Since the last commit**.
- **Side by side**, old at the left, new at the right, lines that are alike beside each other; or in one column, which a narrow window
  (under 760 px) always has. The choice is kept.
- Colours of the language as in the text. Only the words that differ are marked in a changed line; one that is another line nearly as
  a whole has none. A paragraph that was only wrapped anew has just its new words marked.
- Lines that are the same are folded, but for three around each change; a tap on the fold shows them.
- At each change: go to it in the text (also a double tap, Enter), and undo it. In the bar: previous and next, undo all.
- Escape goes back to the text.

## Keys
In the text, changeable in Settings → Source editor → Keys.

| | VS Code and Overleaf | JetBrains |
| --- | --- | --- |
| Next, previous change | Alt+F5, Alt+Shift+F5 | Ctrl+Alt+Shift+Down, Up |
| Show the change at the cursor | Alt+F3 | the same |
| Show all changes | Ctrl+Alt+D | the same |
| Undo the change at the cursor | none at first | none at first |

Settings → Source editor → "Mark changed lines" takes the bars and ticks away; the list stays.

## Code
- `qt/src/editor/TextDiff.*`: lines by git's xdiff (`qt/3rdparty/xdiff`), words by the same on a hunk's words, lines beside each other by their
  likeness. Tests: `TextDiff.*` (`-L editor`).
- `qt/src/app/SourceChanges.*` (`SourceDocument::changes`): compares the text with `TextFile::text` and
  `DocumentSession::textAsOpened` and the last commit's text (`GitControl::compareWithCommit`), after each edit (over 60,000 letters: 0.1 s later, over 400,000: 0.5 s), and undoes changes.
- `LineGutter` (bars), `ChangeTicks`, `ChangeRows` (the lists' rows; the old text has a document of its own for its colours, only while it is
  shown), `ChangePeek.qml`, `ChangesView.qml`, `ChangeLine.qml`. Tests: `TextChangesTest.*` (`-L ui`; `XQT_EDITOR_SHOTS=<folder>` for
  pictures, `XQT_BENCH_TEXT=<kB>` for times).

Comparing takes 1 ms in a text of 200 kB with 40 changes and about 30 ms in one of 2 MB with 400, and is not waited for at a key there
(`TextChangesTest.benchComparing`; a cloud machine with 4 cores, 2027-01-01).

Another text to compare with (a version in git, another copy of the file) is one more `SourceChanges::Base`.

## On the device
- [ ] A tap on the numbers of a changed line with a finger and with the pen; the buttons of the change shown there.
- [ ] The list on a phone and a tablet: scroll, fold, undo, back to the text.
