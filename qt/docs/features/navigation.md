# Back and forward

Back and Forward go through the places you were, across files, like a browser's (2026-12-29). One history per window.

## What is a step
Only jumps, never scrolling or typing:
- a link followed, to a page or into another document ([links.md](links.md));
- a page chosen in the page grid, the sidebar, the contents, the Annotations panel (the view's own jumps);
- **a file opened** (library, file manager, the quick switcher, a recent file) and **another tab shown** (a click on its
  tab, the previous / next tab, the tab overview);
- **a jump in a text written as its source** (Typst, a text file, a `.md` beside its pages): Ctrl+G to a line, a heading
  of the outline (Ctrl+Shift+O), F12 or Ctrl+click to a definition in the same file. One into another file is a step
  through its tab.

Not a step: a review copy and its source (Write ⇄ Review of a Typst file are one document in two modes), closing a tab
(the one shown then is no choice), the library shown.

## Going back
- **Back** first goes through the jumps in the view shown since you came to it, then to the place before: the tab
  before (where it was left), or the cursor before the jump in the text. A tab closed meanwhile is opened again, at its
  page. Forward returns; a new step after going back forgets what was ahead. At most 100 steps are kept.
- **Keys**: Alt+Left / Alt+Right (the system's Back and Forward keys, changeable in Settings → Shortcuts), also while
  the cursor is in a text or Markdown is written on the page (Ctrl+Left / Right move by word there).
- **The mouse's side buttons** (back, forward) anywhere in the window.
- **Buttons**: the arrows at the left end of the tab strip, apart from the tabs by a line. They are arrows (←, →), the
  previous / next tab are chevrons (‹, ›) beside the tabs. Where the tab strip is not shown (phone, Zen, presenting) the
  ← → pill over the page lower left has them, with × to forget the places.

## How it is built
`AppController` (`AppLinks.cpp`): `docBack` / `docForward` hold steps from one place to another (`DocPlace`: tab, file,
page, the cursor of its source). A link pushes its step itself; a tab shown pushes one a moment later (`tabStep`, so
that what passes through tabs on its way, a review's chapter, is one step or none); a source's `jumpTo` emits `jumped`,
relayed by `SourceControl` and `TypstControl`. The view's own page jumps stay in `CanvasView`'s stack, and a step
remembers how deep it was (`depth`): Back takes the view's first. The side buttons: an event filter on the window
(`takeSideButtons`).

Test: `DocumentLinksTest.backAndForwardGoThroughOpenedFilesSwitchedTabsAndJumpsInAText`.
