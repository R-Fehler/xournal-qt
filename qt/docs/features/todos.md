# To-dos

Lists of to-dos of one's own, to write, reorder and link to documents; below them a library-wide list of the to-dos
in the documents (their Markdown task lines), grouped and filtered; a check-box stamp for handwritten to-dos; "Add to calendar" as a one-way hand-off. No scripting.
The author: *"Add a way to sort todos by document source or somehow group them and filter them. … Calendar
is cool. Maybe add the setting to only query checkboxes with todo: in the markdown line or something like that to not
flood the todo list with all per default."*

## The lists

The library's own to-do lists are one Markdown file, **`To-dos/To-dos.md`**, at the top of the library and, where
wanted, in any folder. It is a plain text any editor and Obsidian can change; the app writes only the lines it changes.

```markdown
- [ ] buy ink

## Physics

- [ ] solve sheet 3 📅 2027-01-12 [sheet 3](../Uni/sheet%203.xopp)
- [x] read chapter 2
```

- A **list** is a heading of the file (`## …`); the to-dos before the first one have no name. The order is the file's.
- **The To-dos view** has them on top, each list with a field for a new to-do at its end (Enter writes it and is ready
  for the next), then one for a new list. The first to-do makes the file. The **+** beside To-dos in the sidebar goes
  there and starts writing; so do `--new-todo` and the launcher's shortcut ([quick-note.md](quick-note.md)).
- A tap on the text edits it in place (Enter or a tap elsewhere keeps it, Escape does not). The check box ticks it; it
  stays where it is, struck out, until the view is opened again.
- **Reordered** by the grip at its end (it shows under the mouse, always on a touch screen), also into another list of
  the same file; without dragging by Alt+Up / Alt+Down and the menu (press and hold, right-click). What is indented
  below a to-do moves with it.
- **Linked to documents**: the menu's "Link to a document…" picks one as Ctrl+P does. A link is an ordinary Markdown
  link at the end of the line, relative to the file, so moving a document in the library rewrites it as any other link
  ([links.md](links.md)); it shows as a chip that opens the document. A to-do can have several.
- **Deleted** from the menu; the note at the bottom takes it back.
- In a folder of the library the view shows the lists of that folder and below, and a new to-do goes to the folder's
  own list; "Only in <folder>" switches to the whole library. The view's other filters apply, too. The fields for new
  ones are there while every open to-do is shown.
- In these files every check box is a to-do, whatever the setting below.
- **Open in a tab**, the text is changed there, as one undo step, and saved if it had no other changes. Else the file is
  read and written as one step under its write lock.

### Beside a document

The page sidebar's **To-dos** tab shows only the to-dos linked to the open document. One written there gets the link by
itself, and is in the To-dos view with all others. It goes to the nearest `To-dos/To-dos.md` in the document's folder or
above, else the library's. Done ones are behind "Show done ones". The to-dos inside the document's own text are not
listed there: they are on its pages.

## What a to-do in a document is

A task line of Markdown, anywhere the app has Markdown: a Markdown box of a page, a sticky note's text, a page of a PDF
text document, a `.md` file.

```markdown
- [ ] todo: call the lab 📅 2026-10-12
* [x] todo: send the slides
1. [ ] TODO: book the room due:2026-10-20
```

- Bullets (`-`, `*`, `+`) and numbers (`1.`, `1)`), nested ones too. They are found by the parser (md4c's task lists,
  as the boxes draw them), so an example in a code block is none (`qt/src/markdown/MdTasks.*`).
- **Which lines are to-dos** is a setting (Settings → To-dos → "Collect to-dos from"):
  - **Lines marked as to-dos** (the default): the line has the marker anywhere, upper or lower case. The marker is
    `todo:` unless set otherwise (Settings → To-dos → Marker). The list does not show it. An empty marker lists every
    check box.
  - **Every check box**.
  - A **check-box stamp** (below) always counts.
- **Due date**: Obsidian Tasks' `📅 2026-10-12` (also with the emoji's variation selector), or `due:2026-10-12` /
  `due: 2026-10-12` as an ASCII alternative (`due` as a word of its own: "overdue:2026-…" is none). An impossible date
  (month 13) is none. The list does not show the token; it shows "Today", "Tomorrow", a weekday this week, else the
  date.

## The index

Every task line is read into the library index (`LibraryIndex::todos()`, `todoChanges()`), into each folder's small
"notes" pack beside the bookmarks: document, page (‑1 for a `.md`, which has no pages in the index), its box on the
page (the order of `md::boxesOf`: the Markdown layer's boxes, then the sticky notes' texts), the line in the box,
the text after the check box as written, done or open, the due date, whether it is a stamp, and where its box is
(for a stamp: where its check box is drawn). All task lines are stored, whatever the setting, so changing the
setting needs no new read.

A to-do is found again in its document by its **text and occurrence** (how many task lines of the document before
it have the same text): page and box numbers change when pages and boxes move, the text rarely does. If it is not
there any more, the app says so and the list is made again.

## The To-dos view

**To-dos** in the library's sidebar, with the number of open ones: the lists (above), then "In documents"
(`TodosView.qml`, `LibraryTodosModel`), described here. It follows the library's "Show" filter and Favourites star, as the Bookmarks view does.

- **Grouped** by document (the default: its name, its folder, the count), by folder (the library's top is the
  library's name), or not at all.
- **Sorted** by due date (the soonest first, those without one after them), by document (by name, then in the order
  of the document), or by when the document was last changed. Done ones come after the open ones; groups come in the
  order of their first to-do.
- **Filters**: Open / Done / Open and done; Any due date / Overdue (open ones before today) / Due today / Due this
  week (today until the last day of the locale's week) / No due date; a text (the to-do's text, its document's name or
  folder); "Only in <folder>": the library's current folder and its subfolders (on by default).
- On a phone the filters are one row that scrolls sideways, the rows are 52 px high.
- A **tap** opens the document at the to-do's page with its line in view (a `.md`: the page its line is laid out
  on). Press and hold / right-click: Open at this line, Mark as done / open, Add to calendar.
- The **check box** ticks the to-do in its document:
  - **open in a tab** (any window): changed there, one undo step, as a tap on the box's check box; a document without
    other changes is saved at once (the list reads the file), one with unsaved changes stays unsaved (the list shows
    the new state until the index has it);
  - **not open**: a `.md` through its text (byte for byte elsewhere: a BOM and CRLF stay); a `.xopp` or a PDF with
    notes (also a PDF text document) loaded in the background, changed and saved the way the app saves (a PDF with
    notes: an incremental update), without opening a tab. The `.md` is read and written again as one step under the
    file's write lock (`fileio::FileWriteLock`): a save of the same file by a tab waits for it, and the reverse;
  - **refused with a message**: a read-only file, an archive PDF ("open it to tick the to-do"), an old `.xoj`, a file
    another app changed (our annotations of a PDF with notes edited elsewhere) or that could not be read whole.

## Handwritten to-dos: the check-box stamp

Image button, press and hold (right-click) → "Check box for a handwritten to-do". The hand tool is taken meanwhile
(the tap writes nothing); the next tap on a page puts a tiny Markdown box there whose text is `- [ ] ` (no text) with
its check box under the tap, then the tool before (the pen) comes back to write the to-do beside it. Escape, or
another tool, ends it without a stamp. Placing it is an undo step (two when the page gets its Markdown layer).

- It is an ordinary Markdown task: a tap on its check box ticks it; Xournal++ shows `- [ ]` as text.
- "Is a stamp" is not stored in the file: a box whose whole text is one task without text is one
  (`md::tasks::isStamp`). So a stamp a user typed by hand is one too, and it counts whatever the marker setting.
- In the list it shows **the handwriting beside it** as a picture: the snip's region renderer
  (`qt/src/render/RegionRender`) draws the area from its check box to the page's right side (96 % of its width),
  4.5 check boxes high, through `image://hitpage/…/<page>/area/x,y,w,h` (the hit-page provider's kept documents).
- When handwriting search has read that line ([handwriting-search.md](handwriting-search.md)), its words are the to-do's text
  (filterable, exported); else the picture alone.

## Calendar (one way)

"Add to calendar" on a to-do with a due date:

- **Android**: the calendar app's "new event" screen, filled in (`ACTION_INSERT` on `CalendarContract.Events`: all
  day, the text, "To-do in <document>, page N" and the file link); the user saves it there.
- **Elsewhere** (or when no Android app takes the intent): an `.ics` with one all-day `VEVENT` in the app's cache
  (`<cache>/calendar/`, files older than a day removed, at most 20 kept) opened with the system's app for `.ics`
  (`SystemApps::openWithSystemApp`). If none opens it, the message gives its path.

Why `VEVENT` and not `VTODO`: Google Calendar, Outlook and most phone calendars import events from an `.ics` but
ignore `VTODO`; only Apple Reminders, Thunderbird and some task apps read those. The event is transparent (not
"busy"), has a stable `UID` per to-do (apps that go by it replace an earlier import) and a `URL` back to the page
(`file:///…/name.xopp#page=N`).

The view's ⋮ menu: **Export open to-dos** of the list (its filters apply; done ones never) as an `.ics` (those with a
due date) or as Markdown (`# To-dos of <library>`, a heading per document, `- [ ] text 📅 date ([page N](../link))`).

Nothing comes back: no sync, no reminders, no account access (decided by the author).

## Files

| What | Where |
| --- | --- |
| Task lines, due dates, stamps | `qt/src/markdown/MdTasks.*` |
| The index | `qt/src/shell/LibraryIndex.h`, `LibraryIndexQueries.cpp` (`Todo`, `todos()`, `todoChanges()`) |
| The setting, finding a to-do again, writing a closed `.md` | `qt/src/shell/Todos.*` |
| The view's model | `qt/src/shell/LibraryTodos.*` |
| The lists' text: read, and each change | `qt/src/shell/TodoLists.*` |
| Their rows, in the view and beside a document | `qt/src/shell/TodoListsModel.*`, `TodoLists.qml`, `DocumentTodos.qml` |
| Ticking, opening, the stamp, the calendar (window side) | `qt/src/app/AppTodos.cpp` |
| The stamp on the canvas | `qt/src/canvas/TodoStamp.*` (`CanvasView::addTodoStamp`, its tap in `tapAt`) |
| `.ics` and Markdown | `qt/src/shell/TodoCalendar.*`; Android: `XournalActivity.insertCalendarEvent` |
| The view | `qt/src/app/qml/TodosView.qml` (in `HomeView.qml`) |
| Tests | `qt/tests/shell/TodosTest.cpp`, `TodoListsTest.cpp`, `qt/tests/ui/TodosTest.cpp` |

## Open

- A to-do is dragged within one file only (its lists), not to the lists of another folder.
- The calendar's Android intent and the `.ics` hand-off on Android (a file in the app's cache: needs Qt's file
  provider) are untested on a device.
- A stamp's text from handwriting search needs the recogniser; without it the picture alone.
- Pages of a PDF text document: a to-do toggled in a closed one is saved into the PDF; its carried `name.md` follows
  with the save.

## On the device

What only a real device, screen or another app can show; walked before a release from the [device checklist](../testing/device-checklist.md).

- [ ] Android: "Add to calendar" for a to-do opens the calendar's new event.
- [ ] A tablet and the phone: a to-do dragged by its grip with a finger, also past the edge of the list (it scrolls on);
  the row being written stays above the on-screen keyboard.
