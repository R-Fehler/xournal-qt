# Scrolling with the touchpad and with a finger

How the pages, the page grid and the lists move under two fingers on a touchpad and under one finger on a touch screen.
Snapping to pages is in [toolbox.md](toolbox.md) ("Read only and presenting"), pinching and turning in
[canvas-rotation.md](canvas-rotation.md).

## The touchpad's glide

Two fingers scroll; lifted while they still move, the content glides on with the speed of the last 120 ms and slows
down. Two fingers put down again stop it. Fingers that rested before they were lifted (110 ms) leave no glide. The same
on the canvas and in the lists and grids (page grid, page sidebar, library, tab overview, contents, tags, to-dos,
history). A mouse wheel never glides on the canvas.

**What the platforms send** (Qt 6.10's source, read 2026-12-27):

| Platform | Phases | What the app does |
| --- | --- | --- |
| Wayland | begin, updates, end | glides at the end. Qt sends the begin, the end and every diagonal move **twice**, the second time without a delta: those are skipped, a second end does nothing (it called the view back from the page it was snapping to) |
| X11, and XWayland | **none** (`NoScrollPhase`, as a mouse wheel) | the scroll is over when nothing came for 40 ms, then it glides |
| macOS | begin, updates, momentum, end | follows the system's momentum |
| Windows | none; the system sends its glide as more wheel events | follows them |

- **The AppImage runs on XWayland** in a Wayland session: it carries only Qt's `xcb` platform plugin (what
  linuxdeploy's Qt plugin takes; `xqt-release.yml`). There the touchpad never had a phase, and the canvas took it for a
  mouse wheel and stopped dead. The `.deb` uses the system's Qt and runs on Wayland when `qt6-wayland` is installed.
- **On X11 a touchpad is told from a wheel by its deltas**: a wheel's notches (120) and the parts of a notch a
  high-resolution wheel sends are multiples of 15; one delta that is not makes the scroll a touchpad's. When the fingers
  stop fast and stay down, it glides all the same: X11 does not say that they still rest there.
- **Fingers seldom leave together.** With one of the two left on the touchpad, libinput waits up to 100 ms before it
  ends the scroll and sends nothing meanwhile. The end counted as a rest after 60 ms; now after 110 ms.
- **The speed goes by the events' own times** (the compositor's), not by when the app got to them: a busy UI thread
  takes a whole swipe from the queue at once.
- **Lists and grids**: Qt Quick's Flickable has no glide of its own on Linux. `TouchpadMomentum { flickable: … }` takes
  the touchpad's events before the Flickable does (an event filter: Qt names the core pointer as their device on
  Wayland, so a `WheelHandler` for touchpads does not always see them) and flicks it at the end.

**When it does not glide**: `XQT_LOG_INPUT=1 xournal-qt 2> input-log.txt`, scroll with two fingers and lift them while
moving, a few times, on a document and in the page grid. The log says the platform and Qt's version, every wheel event
with its phase, deltas, time and device, and what followed:

```
[input    1203 ms] platform=wayland Qt 6.10.2
[input    1203 ms] Wheel phase=begin pixel=(0,0) angle=(0,0) time=81223 source=0 modifiers=0 device="…" …
[input    1211 ms] Wheel phase=update pixel=(0,-9) angle=(0,-108) time=81231 …
[input    1290 ms] Wheel phase=end pixel=(0,0) angle=(0,0) time=81309 …
[input    1290 ms]   -> the fingers left the touchpad: the canvas glides on at (0.00,-1.21) px/ms
```

`phase=none` with `platform=xcb` is X11 or XWayland. An `end` more than 110 ms after the last `update` is taken for a
rest (`WheelGlide::REST_MS`).

## One finger keeps to one direction

A finger scrolls the way it started, as on a phone, until it is lifted; the next finger chooses anew.

| The first movement (8 px) | What scrolls |
| --- | --- |
| steeper than 60° | up and down only, the momentum too |
| flatter than 30° | sideways only; on a page wider than the view both ways (looking around on a page zoomed into) |
| between them | both ways |

- The first few pixels follow the finger both ways, so the page never waits; what went across the chosen direction is
  taken back when it is chosen.
- A page that fits the width does not move under a finger that started sideways, wherever it goes later.
- Two fingers (pinching, turning) and the one left of them move freely. The pen, the mouse and the touchpad are as before.
- On a turned canvas the directions are the page's, not the screen's.
- The **page grid**, the **library's** and the **recent** grid scroll up and down only. They stay where they are under a
  finger that started sideways (a Flickable scrolls as soon as a finger strayed far enough up or down), and such a
  swipe never opens the page or the document it began on. A page or a card held first is dragged as before, and
  the strip of hits on a card of the extended search is swiped sideways as before.

## How fast a glide gets

A finger on a touchpad has less room than one on the screen. So a slow swipe glides on as fast as the fingers were (up to
0.6 px/ms), a quicker one faster than they were (up to 2.6 times), and a quick swipe in the direction of a glide that is still going adds to it,
up to 24 px/ms (`WheelGlide::faster`, `SWIPE_MS`, `FASTEST`). Fingers just put down stop it. The lists and the source editors
do the same; Qt's own limit for them (`maximumFlickVelocity`) is raised to that. macOS and Windows glide by themselves.
Tests: `CanvasReplayTest.quickTouchpadSwipesGoFarAndAddUp`, `CalcCellsUiTest.theSourceGlidesOnUnderTheTouchpad`.

## Code

| Where | What |
| --- | --- |
| `qt/src/canvas/WheelGlide.*` | the speed at the lift; which platform sends no phases; a touchpad told from a wheel |
| `qt/src/canvas/CanvasInput.cpp` (`wheelEvent`) | the canvas |
| `qt/src/quick/FlickableGlide.*`, `qml/TouchpadMomentum.qml` | lists and grids |
| `qt/src/canvas/ScrollAxis.h` | which way a finger chose |
| `CanvasInput::alongTouchAxis` | one finger on the canvas |
| `qt/src/quick/TouchAxisLock.*` | the grids: not interactive while a finger that started sideways is down |
| `qt/src/quick/InputLog.*` | `XQT_LOG_INPUT` |

## Tests

`CanvasReplayTest.touchpad*`, `SidewaysTest.theTouchpad*` (`-L canvas`): the glide, the fingers lifted one after the
other, a swipe that arrives in one go, the end sent twice, the touchpad and the wheels on X11.
`MainWindowTest.pageGridKeepsScrollingAfterTouchpadLift`, `.gridsGlideWhateverTheDeviceAndThePhases`,
`HomeScreenTest.theLibraryGridGlidesAfterTouchpadLift` (`-L ui`).
`CanvasReplayTest.aFingerScrollsAlongTheAxisItStartedOn`, `.aFingerThatStartedSidewaysDoesNotScrollAPageThatFits`,
`.aPinchAndTheFingerLeftOfItMoveFreely` (`-L canvas`); `MainWindowTest.aFingerThatStartedSidewaysLeavesThePageGridWhereItIs`,
`HomeScreenTest.aFingerThatStartedSidewaysLeavesTheLibraryGridWhereItIs` (`-L ui`); `TouchAxisLockTest.*` (`-L quick`).

## On the device

- [ ] The touchpad's glide on a laptop, in a Wayland session with the `.deb` and with the AppImage (XWayland), and in an
      X11 session: a quick swipe glides on, a slow scroll stops where the fingers stop, two fingers put down stop the
      glide. In a document, the page grid and the library. If it stops dead: the log above.
- [ ] X11 / XWayland: no hitch between the lift and the glide (it starts 40 ms after the last movement), and a mouse
      wheel, also a high-resolution one, still scrolls without a glide.
- [ ] One finger on the phone and the tablet: a thumb's curved swipe up scrolls straight up; a diagonal drag moves both
      ways; zoomed in, a sideways drag looks around freely. The page grid and the library stay still under a sideways
      swipe. The first pixels do not jump visibly when the direction is chosen.
