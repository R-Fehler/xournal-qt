# Zen, read only and Read

Zen hides everything around the page; read only keeps the page from being written on; Read is both, in full screen.
The author: "The idea of the small dot chrome is to be invisible and produce a zen mode UI which fitted also for tiny
screen document reading and referencing"; Zen can write, and its only control is a pill on a dot.

Three switches, each on its own; the window's state (full screen) is the third:

| | What | How |
| --- | --- | --- |
| **Full screen** (`win.modes.fullScreenMode`) | the compact chrome in a full-screen window | F11, the top bar's button |
| **Zen** (`win.modes.zen`) | everything around the page hidden: the toolbox (docked, floating, the phone's dock), the top bar, the tab strip and the tab dots, the phone's app bar, the sidebar and its arrow, the view pill, the back / forward pill and the other pills over the page (`win.modes.hudHidden`). The pen keeps writing | the top bar's Zen (`zenButton`, in its first layout on every screen, phones too), ⋮ → View → Zen (checkable), **Ctrl+Alt+Z** (changeable), the floating toolbox's ⋯; automatic in a tiny window |
| **Read only** (`win.modes.readOnly`) | the page cannot be written on (`DocumentCanvas.readingOnly`): the pen and the fingers scroll, PDF text can be selected and copied; the left and right fifths of the page turn the pages | ⋮ → View → Read only (checkable), the dot's pill, the floating toolbox's ⋯ |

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
(`docModeButton`, `ViewModes.cycleDocMode`). Read only ends the text on the page; ink ends both. Not where read only
is not offered (the home screen, a text file, the replay).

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
for them) and keep their way (a long press selects the word, the knobs widen it). Taking a tool that writes (the pen,
the highlighter, the eraser, a shape, text…: the tool bar or its keys) ends read only: ink again, and the mouse draws
(`ViewModes`, `onToolChanged`). The hand, the select tools and the laser keep reading.

## Read only

There is no lock mark. The first stroke tried while read only (a pen or mouse drag with a tool that writes;
`CanvasView::writingRefused`) shows a small note at the pen for a moment, once until read only is turned off
(`readOnlyNote`): "Read only — tap the dot to write" in Zen, "Read only — ⋯ → Read only to write" in full screen,
"Read only — ⋮ → View → Read only to write" in a window. The edge fields turn the pages (`readingTapFields`,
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
dot, the pill and its entries, Zen writes, the note once), `ReadingPhoneTest` (`ReadingPhone.ui@phone`),
`ToolboxTest.zenIsOnTheTopBarAtEverySize`, `ToolboxTest.backLeavesZen`, `EscapeOrBackTest` (each order with Esc and
with Back; the page grid before presenting and full screen), `EscapeKeysTest.backWithNothingLeftAsksBeforeLeaving`, `PhoneChromeTest.zenIsAutomaticOnlyInATinyWindow`,
`PhoneChromeTest.presentingWithoutControlsHasTheZenDot`, `MainWindowTest.presentingWithoutControls`,
`ReadingTest.theModeSwitcherInThePillAndOnTheDot`, `ReadingTest.presentingThePillIsFaintAndTheFirstTouchWakesIt`,
`MainWindowTest.readingTheLeftButtonSelectsTextAndTheRightOpensTheMenu`. The back gesture
itself is on the device checklist.

## On the device

What only a real device, screen or another app can show; walked before a release from the [device checklist](../testing/device-checklist.md).

- [ ] Zen's dot is faint but findable on a projector and in sunlight.
- [ ] The mode's hue on the pill and the dot: told apart at a glance, not loud on a white page; the dot held with a
      finger switches without opening the pill.
- [ ] Presenting on a touch screen: the faint pill wakes on the first tap, acts on the second.
- [ ] A desktop: full screen with a selected sticky note, then with an armed snip: Esc unselects or puts the snip
      away, the next Esc leaves full screen. Presenting likewise (the second Esc ends presenting).
- [ ] Android: Back closes a sheet or the drawer, then leaves Zen, then closes what is open; with nothing of that
      open it leaves the app as before. The back gesture over the replay's slider.
