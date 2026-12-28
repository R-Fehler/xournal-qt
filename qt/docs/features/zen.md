# Zen, read only and Read

Zen hides everything around the page; read only keeps the page from being written on; Read is both, in full screen.
The author: "The idea of the small dot chrome is to be invisible and produce a zen mode UI which fitted also for tiny
screen document reading and referencing"; Zen can write, and its only control is a pill on a dot.

Three switches, each on its own; the window's state (full screen) is the third:

| | What | How |
| --- | --- | --- |
| **Full screen** (`win.modes.fullScreenMode`) | the compact chrome in a full-screen window | F11, the top bar's button |
| **Zen** (`win.modes.zen`) | everything around the page hidden: the toolbox (docked, floating, the phone's dock), the top bar, the tab strip and the tab dots, the phone's app bar, the sidebar and its arrow, the view pill, the back / forward pill and the other pills over the page (`win.modes.hudHidden`). The pen keeps writing | the top bar's Zen (`zenButton`, in its first layout on every screen, phones too), ⋮ → View → Zen (checkable), **Ctrl+Alt+Z** (changeable), the floating toolbox's ⋯; automatic in a tiny window |
| **Read only** (`win.modes.readOnly`) | the page cannot be written on (`DocumentCanvas.readingOnly`): the pen and the fingers scroll, PDF text and the text of a Markdown file can be selected and copied; the left and right fifths of the page turn the pages; nothing changes the document (below) | the mode switcher (below), the Zen dot held |

Combinations:

- **Read** (Ctrl+Alt+R, ⋮ → View → Read, the top bar's Read): Zen and read only, in full screen (a tiny window stays
  a window). Ctrl+Alt+R again ends it: read only off, and Zen and full screen where Read turned them on. Esc ends it and
  leaves Zen. "Show controls" leaves only Zen (read only and full screen stay).
- **Present without controls** (Ctrl+F5, the Present button held, ⋮ → View): presenting in Zen. While presenting, Zen
  is `win.modes.presentClean` (not the window's own Zen, which comes back when presenting ends). Presenting with the controls
  has no dot; Ctrl+F5 and the floating toolbox's ⋯ → "Hide the tools" hide them.
- **A tiny window** (under 360 px either way: split screen, a pop-up window): Zen is on of itself (`win.modes.zenAuto`).
  Leaving it there is remembered for tiny windows (`layout/tiny/zen` = `off`); turning it on there again makes it
  automatic again.

## The dot

Zen's only mark (`zenDot`): a 10 px dot in the mode's color with a light rim in the lower right corner of the page,
where the view pill is, clear of the safe area (`win.layout.canvasControlsRight`, `canvasControlsBottom`). It shows at
about 60 % and fades to about 20 % after 2 s; the mouse or the pen near it (a 128 px square around the corner,
`zenNear`, looked through by the page) make it clearer (90 %). Its target is 48 px. A tap opens **the view pill** in its
place (`zenPill.opened`; the author, 2026-12-22: "when pressing the dot it should now expand into the normal pill we have
in normal mode, with the additional toggle to exit zen"); the page does not move. Everything is the view pill's: the
mode, the page number (all pages), the zoom and its fits, full screen, and **Zen's switch** (`pillZenButton`, on),
which leaves Zen. (Zen's own small pill of before - Show controls, Read only, the page, two fits - is gone: the same
things twice.)

A tap on the page closes it and writes nothing (`zenPillCatcher`); so do Esc and its entries but the switch. In Zen
with read only on, a finger's tap in the middle of the page opens the pill too (`DocumentCanvas.middleTapped`, after the double tap's
time: a double tap still zooms).

## The mode switcher

A document is in one of three modes (`win.modes.docMode`): **ink** (the pen writes; red), **text on the page**
(Markdown written on the page; blue) and **read only** (grey). One button at the start of the view pill shows the mode
(its icon in the mode's color, the pill tinted with it) and a tap goes to the next one: ink → text → read only → ink
(`docModeButton`, `ViewModes.cycleDocMode`). On a phone it is in the pill with the page number (`dockPillMode`), held
sideways beside the page number in the app bar (`phoneModeButton`). Read
only ends the text on the page (also what is written beside it); ink ends both. The toolbox and the top bar have a set
of tools for each mode ([toolbox.md](toolbox.md), "A set for each mode"). Not where read only
is not offered (the home screen, the replay, a file that is only shown).

A **text file** (`.md`, `.txt`) has no ink: it is written (text) or read only, and the switcher goes from one to the
other. A **Typst file** has its own three: write (blue), review (frozen pages to write on; red) and read only
([typst.md](typst.md), "Review").

In Zen the dot takes the mode's color, and holding it goes to the next mode; the mode's name shows above the dot for a
moment (`zenDotModeName`). A tap still opens the dot's pill.

Presenting with the tools the view pill stays, faint (25 %) over the slide until the mouse or the pen comes near. A
finger's first tap on it only wakes it (for 4 s), the second acts (`viewPillWake`). Presenting without the tools has
the Zen dot, as before.

## Selecting text with the mouse

While reading (read only on), the mouse's left button works as in any PDF reader, whatever tool is in hand but the
select tools and the laser (`CanvasInput::readsWithMouse`):

- a drag that starts on PDF text selects from there to the mouse (`CanvasView::selectPdfTextBetween`); one that
  starts beside the text scrolls, as the hand;
- two clicks select the word, three its line;
- a click is a click (it ends a selection elsewhere);
- the right button opens the menu only (`CanvasView::contextOnlyMenu`); it does not select the word as a long press
  does. Outside reading it still does (the mouse's quick way to PDF text with the pen in hand).

Only the mouse and the touch pad: the pen and fingers are not mouse events (`CanvasInput::mouseEvent` returns early
for them) and keep their way (a long press selects the word, the knobs widen it). The hand taken from the rail scrolls
where the mouse drags, on text too; its clicks select as above.

**In a Markdown file** (`.md`, `.txt`; the notes' canvas and the reference) the same works on the text it shows, with
the same pill (copy, look up) and knobs. `CanvasView`'s functions for PDF text act on a `DrawnTextSelection` there:

- The text is selected **as it is drawn**, not as its source (`md::wordAt`, `md::placeNear`, MdSelect.h). A place is a
  byte in the text of an item of the layout, so what is marked is what is copied.
- **What is copied reads as on the page**: no marks, a list's bullets, numbers and check boxes (`[ ]`, `[x]`) in front
  of their items, a tab between the cells of a table's row, an empty line between blocks, a formula as its TeX (`$…$`).
  A picture is left out. A part of one paragraph or list item is copied alone, without the item's marker.
- **It goes over the pages**: a drag on to the next page selects up to there, a paragraph that goes on reads on, and what
  a page repeats from the one before (a table's header, a code fence) is copied once. Select all (Ctrl+A, the right
  button's menu) is the whole file.
- The hand and the pens as on a PDF. The rail's text tool (`pdfTextButton`, "Select text" there; no list and no copying
  of handwriting) selects with the mouse and the pen, also after the hand was taken. A drag that starts on a link selects,
  a click follows it. The knobs stop at each other.
- It is dropped when the text or its pages change (another program's change, the page size, pages or one continuous page)
  and when the file is written again.

**Ctrl+C** copies selected text, of a PDF as well (it was only the pill's); it is unselected then, as with the pill.

## Read only

The document cannot change (the author: "read only must not modify the document"; "with pens hidden in read-only … the
mode switcher is the one way back"). It is the window's mode, for every document in it:

- **What writes is not there**: the toolbox has reading's tools; ⋮, the page menu, the page grid, the layers, the to-dos
  and the reference show nothing that changes the document (pages added, moved, turned, their background and size,
  chapters, layers, tags, a password, other apps' annotations, find and replace, writing in the reference). Saving,
  sharing, exporting, copying and extracting pages stay, and so do bookmarks (the author's list for the reading rail).
- **What is tried all the same does nothing**: every command that changes the document asks
  `AppController::refuseWhileReading()` first (plugins: `ops::Operations::readingOnly`; the canvas: `readingOnly`;
  what acts on a selection, a note or the clipboard: `CanvasActions::Policy::readingOnly`). The keys of the tools that write
  (P, H, E, T, …), undo, paste, cut, delete, a new page, an image and the others only show the note.
- **The way back** is the mode switcher (Read ends with its own keys and Esc). Choosing a tool does not end read only. The
  tool in hand when it began is back in hand when it ends, whatever was taken to read (`AppController::setReadingMode`).
  A new document and a quick note end it too: they are made to be written in.

**A Markdown file** (`.md`; a `.txt` the same) is read only as any document: no cursor, nothing typed, no check box
switched. Its text is selected and copied (above). The select tools for elements are the hand there (a page's text is
one element: selected, it would be missing from the file for as long, `CanvasView::readsTextFile`). Its format bar goes, the toolbox comes with reading's tools (it has none while a text file is written,
`win.layout.toolboxFits`) and the top bar has reading's commands; on a phone the dock has them, and the switch is a
cell of the dock while it is written (`dockModeButton`). The edges turn its pages; on one continuous page they go a
screen on or back. Zen, full screen and Read work with it. A change made by another program is still read in: the file changed, not the
reader.

There is no lock mark. The first stroke tried while read only (a pen or mouse drag with a tool that writes;
`CanvasView::writingRefused`) shows a small note at the pen for a moment, once until read only is turned off; a key or a
command that is refused shows it each time, over the page's lower edge (`readOnlyNote`): "Read only — to write, tap the
mode switcher (the eye by the page number)", in Zen "… hold the dot (the mode switcher)". The edge fields turn the pages (`readingTapFields`,
[toolbox.md](toolbox.md), "Zen, read only and presenting").

## Leaving

Esc and Android's Back (the key and the back gesture; the author: "the back gesture or button should leave zen mode on
android") take the steps below: a popup in front first, the pill, a selection, presenting; then Zen (the pill closes
with it; Read ends: read only off, and the full screen it entered; presenting without controls gets its controls back
and goes on). Zen's keys again and "Show controls" leave it too; Read ends with its keys again. Showing the home screen
ends Zen by hand, Read and read only.

## Esc and Back

Esc and Back each have one `Shortcut` in the window (`WindowShortcuts.qml`: `escapeShortcut`, `backShortcut`), and a
press does the first step of one ordered list that applies; the next press does the next one. (One shortcut per key:
two enabled shortcuts of the same key are "ambiguous" to Qt, and then neither acts.)

0. What is in front takes the key itself: a popup (a modal one, or one that closes on Esc, gets the key before the
   window's shortcuts; Back also waits while a sheet, a dialog, the tool editor, the stickers or the emoji count
   themselves open, `win.takeBack`), and an item that claims it while it has the focus (the page jump, a search
   field, a text being typed).
1. The presenter's pill folds (presenting with two screens, [presenter-view.md](presenter-view.md)).
2. The page sidebar's drawer closes; on the home screen the library sidebar's.
3. The page grid: its selected pages are unselected, else it closes (presenting goes on, full screen stays).
4. The curtain's handles hide.
5. The selection: selected elements, a sticky note or PDF text are unselected.
6. An armed snip is put away.
7. The armed to-do stamp is put away.
8. The replay ends.
9. Presenting ends; full screen stays.
10. Zen: the pill closes first, then Zen ends. Read ends with it (read only, and the full screen it entered).
11. Full screen ends.

Esc and Android's back key (and gesture) take the same steps (the author: "I want a consistent android back
behavior"). When no step is left, Back on Android asks first: "Leave Xournal Qt?" (`LeaveAppDialog`; Stay, Back
again or a tap outside keep the app; Leave closes the window as ⋮ → Quit does, unsaved documents asked about first).
Elsewhere Back with no step left is the system's.

## Code and tests

`ViewModes.qml` (`win.modes`: full screen, Zen, read only, presenting), `ZenDot.qml`, `ZenPill.qml`, `ReadOnlyNote.qml`,
`ReadingFields.qml`, `WindowShortcuts.qml` (the keys and the Esc/Back list), `LeaveAppDialog.qml`.

Tests (label `ui`): `ReadingTest` (in ToolboxTest.cpp: Read, read only on its own, Zen hides all but the page and the
dot, the pill and its entries, Zen writes, the note once; `readOnlyLocksTheDocumentAndTheSwitcherIsTheWayBack`), `HomeScreenMarkdownTest.aMarkdownFileIsReadOnlyByTheModeSwitcher`
and `aPhoneSwitchesAMarkdownFileToReadOnly`,
`theTextOfAMarkdownFileIsSelectedAndCopiedWhileReadOnly`, `ReadingPhoneTest` (`ReadingPhone.ui@phone`),
`ToolboxTest.zenIsOnTheTopBarAtEverySize`, `ToolboxTest.backLeavesZen`, `EscapeOrBackTest` (each order with Esc and
with Back; the page grid before presenting and full screen), `EscapeKeysTest.backWithNothingLeftAsksBeforeLeaving`, `PhoneChromeTest.zenIsAutomaticOnlyInATinyWindow`,
`PhoneChromeTest.presentingWithoutControlsHasTheZenDot`, `MainWindowTest.presentingWithoutControls`,
`ReadingTest.theModeSwitcherInThePillAndOnTheDot`, `ReadingTest.presentingThePillIsFaintAndTheFirstTouchWakesIt`,
`MainWindowTest.readingTheLeftButtonSelectsTextAndTheRightOpensTheMenu`. The back gesture
itself is on the device checklist. Label `canvas`: `TextDocumentTest.theTextIsSelectedAndCopiedWhileReadOnly` (over
pages, the knobs, select all, dropped with a change); label `markdown`: `MdSelect` (words, lines, what is copied).

## On the device

What only a real device, screen or another app can show; walked before a release from the [device checklist](../testing/device-checklist.md).

- [ ] Zen's dot is faint but findable on a projector and in sunlight.
- [ ] Read only, a stroke with the pen: the note is read before it fades and names a button that is found at once.
- [ ] A `.md` on a phone, read only: a tap in the text opens no keyboard; the edges turn its pages.
- [ ] A `.md` on a phone, read only: a long press selects the word, both knobs follow the finger line by line, and the
      copied text pastes into another app.
- [ ] The mode's hue on the pill and the dot: told apart at a glance, not loud on a white page; the dot held with a
      finger switches without opening the pill.
- [ ] Presenting on a touch screen: the faint pill wakes on the first tap, acts on the second.
- [ ] A desktop: full screen with a selected sticky note, then with an armed snip: Esc unselects or puts the snip
      away, the next Esc leaves full screen. Presenting likewise (the second Esc ends presenting).
- [ ] Android: Back closes a sheet or the drawer, then leaves Zen, then closes what is open; with nothing of that
      open it leaves the app as before. The back gesture over the replay's slider.
