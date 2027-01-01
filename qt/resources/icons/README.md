# Additional icons

Icons from [Lucide](https://lucide.dev) (ISC license), in the style of upstream Xournal++'s Lucide icon theme
(`ui/iconsLucide-light`), for features the upstream theme has no icon for. Copied next to the upstream icons at
build time (`qt/cmake/XqtApp.cmake`).

The formatting bar's icons (`xqt-code`, `xqt-code-block`, `xqt-sigma`, `xqt-sigma-block`, `xqt-list-todo`, `xqt-quote`, `xqt-table`,
`xqt-plus`, `xqt-align-*`) are Lucide's; `xqt-rule`, `xqt-footnote`, `xqt-page-break`, `xqt-row-*`, `xqt-column-*` and `xqt-note-space` (a slide with space for notes
around it) are drawn in the same style for this app, as is `xqt-select-more` (a dashed selection with a plus: "Select
more" in the selection's pills).

`xqt-star` and `xqt-bookmark` are Lucide's (`star`, `bookmark`); `xqt-star-filled` and `xqt-bookmark-filled` are the
same shapes filled (a favourite, a bookmarked page).

The adaptive tool bar (qt/adaptive-toolbar; icons that must be clear without a tool tip, e.g. on a phone):

- Lucide's, as they are: `xqt-share` (`share-2`), `xqt-page-text` (`file-text`: writing
  on the page), `xqt-file-output` (`file-output`), `xqt-pencil` (`pencil`), `xqt-file-pen` (`file-pen-line`),
  `xqt-image-off` (`image-off`), `xqt-copy` (`copy`), `xqt-archive` (`archive`), `xqt-palette` (`palette`),
  `xqt-scaling` (`scaling`), `xqt-panel-top` (`panel-top`), `xqt-book-open` (`book-open`: two pages side by side),
  `xqt-page-single` (`rectangle-vertical`: one page), `xqt-eraser-whiteout` (`paint-roller`: the eraser paints
  white), `xqt-tools-more` (`chevrons-right`: "more tools").
- Drawn in the same style: `xqt-finger-draw` (Lucide's `pointer` with a stroke at the fingertip: the finger draws),
  `xqt-mark-text` (lines of text, one of them highlighted: mark PDF text), `xqt-text-box` (a dashed box with a T: a
  text box) and `xqt-eraser-stroke` (a small eraser over a stroke: erase whole strokes).

`xqt-flag` is Lucide's `flag`: a milestone of the version history (qt/docs/features/hybrid-pdf.md, "Version history");
the History button of the page sidebar is `xqt-history` (Lucide's `history`).

`xqt-sliders` is Lucide's `sliders-horizontal`: the library's **View** button (how the cards are shown).

`xqt-curtain` (a page with its lower part covered: the curtain, qt/docs/features/curtain.md) and `xqt-spotlight` (black with a
rounded hole: the spotlight) are drawn in the same style.

`xqt-help` is Lucide's `circle-help`: Help (the introduction, the tutorial, the keyboard shortcuts; qt/docs/features/onboarding.md);
`xqt-keyboard` is Lucide's `keyboard`: Help → Keyboard shortcuts.

`xqt-rotate-left` and `xqt-rotate-right` are Lucide's `rotate-ccw-square` and `rotate-cw-square`: turning pages
(qt/docs/features/page-rotation.md).

`xqt-snip` is Lucide's `scissors`: the snip tool (copy the picture of a part of a page, qt/docs/features/snip.md).
`xqt-replay` is Lucide's `circle-play`: "Replay the writing" in the command bar (qt/docs/features/timeline.md).
`xqt-lock` is Lucide's `lock`: read only (full screen and presenting without ink; qt/docs/features/toolbox.md, "Reading").
`xqt-snip-rect` and `xqt-snip-lasso` (a dashed rectangle or lasso with small scissors: the snip's two shapes, the
toolbox's snip entry and the select list) are drawn in the same style.

`xqt-sticker` is Lucide's `sticker` (a sheet with a peeled corner and a smile): the sticker tool (qt/docs/features/stickers.md).

`xqt-zap` is Lucide's `zap`: Quick note (qt/docs/features/quick-note.md).

`xqt-group` and `xqt-ungroup` are Lucide's `group` and `ungroup`: grouping the selected elements and ungrouping them
(the selection's pill, qt/docs/features/groups.md).

`xqt-replace` (a dashed box, an arrow down to a solid one: find and replace, qt/docs/features/md-editor.md) is drawn in the same
style, after Lucide's `replace`.

`xqt-tag` is Lucide's `tag`: the library's **Tags** tab and a document's "Tags…" (qt/docs/features/tags.md).

`xqt-moon` is Lucide's `moon`: dark pages (qt/docs/features/dark-pages.md).

`xqt-zen` (a page with a small dot in its lower left corner: Zen, only the page and the dot; qt/docs/features/zen.md) is drawn
in the same style.

`xqt-volume` and `xqt-volume-off` are Lucide's `volume-2` and `volume-x`: the recordings on or off in the replay's play
bar (qt/docs/features/timeline.md).

`xqt-plugin` is Lucide's `puzzle`: a plugin's command without an icon of its own, Settings → Plugins
(qt/docs/features/plugins.md); `xqt-function-plot` is Lucide's `chart-spline`: "Plot a function…".

`xqt-paper-blank`, `xqt-paper-lined`, `xqt-paper-squared` and `xqt-paper-dotted` (a page with its paper: which page "Add page"
adds, qt/docs/features/add-page.md) are drawn in the same style.

`xqt-pilcrow`, `xqt-heading-1`, `xqt-heading-2`, `xqt-heading-3` and `xqt-zoom` are Lucide's `pilcrow`, `heading-1` to
`heading-3` and `zoom-in`: the block's kinds on the rail while text is written on the page, and the zoom of a phone's
reading tools (qt/docs/features/toolbox.md, "A set for each mode").

`xqt-text-style` is Lucide's `baseline`: the size and the colour of a text, on the rail while text is written on the page
(qt/docs/features/md-editor.md, "Size and colour of a text").

`xqt-grip` is Lucide's `grip-vertical`: the handle a to-do is dragged by to another place (qt/docs/features/todos.md).

Typst's review (qt/docs/features/typst.md, "Review"): Lucide's `xqt-snowflake` (`snowflake`: the frozen pages) and
`xqt-check-circle` (`circle-check`: a review copy resolved).

`xqt-comment` is Lucide's `message-square`: a comment on a mark (qt/docs/features/comments.md).

`xqt-arrow-left` and `xqt-arrow-right` are Lucide's `arrow-left` / `arrow-right`: Back and Forward through the places
visited (qt/docs/features/navigation.md), unlike the chevrons of the previous / next tab.

`xqt-calculator` is Lucide's `calculator`, `xqt-paste` its `clipboard-paste`; `xqt-size-reset` its `minimize`; `xqt-calculator-simple` and `xqt-calculator-mini` are drawn after it: the calculator with fewer keys
and only its display (qt/docs/features/calculator.md).

`xqt-git-branch` and `xqt-sync` are Lucide's `git-branch` and `refresh-cw`: git in the library (qt/docs/features/git.md).
