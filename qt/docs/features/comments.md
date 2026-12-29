# Comments on marked text and areas

Mark something, tap the mark again, write what you think of it. The comment lies **on the page**, in the margin beside
its mark, not behind an icon: it is seen while reading, printed and exported like everything else on the page.

## Using it

- **Marking stays silent.** The highlighter and the PDF text marker (highlight, underline, strike through) work as they
  always did.
- **A later tap on a mark** offers **Comment**: with the highlighter, the PDF text tool, the hand or a finger. A
  **right click** (or a long press) on a mark offers it too, among the usual entries. Two quick taps of a finger zoom.
- **Comment** on selected PDF text (the pill of the selection) highlights the text and comments on it in one go.
- The card opens with the cursor on it: type Markdown, or write on it with the pen. It grows with its text. Esc or a
  press elsewhere ends it; a card nothing was written on goes again, with the margin made for it.
- **A tap on a commented mark, or on its card**, selects the card: an outline around the mark and a thin line to it (on
  the screen only), and the pill with **Edit**, **✓ Resolve**, copy, cut and delete.
- **Resolved**: off the page, kept in the [Annotations panel](annotations-md.md). It can be opened again there.
- **The Annotations panel** lists the marked text with the comment under it. Every row has ✓ and a bin. Several are
  chosen with Ctrl or Shift + click, or **Select comments** in the filter menu, and resolved or deleted together. The
  line "*n* resolved" shows them, or deletes **all** of them. Nothing is asked first: the message offers **Undo**, and
  each is one undo step. The Markdown export writes the marked text as a quote and the comment under it; resolved ones
  are left out.

### Where a card goes

At its mark's height in the **right** margin; if that is taken there (nothing free within 72 pt), in the **left** one;
else the nearest free place of both. A page without [space for notes](note-space.md) gets it with its first comment,
that page only. A full page: the card lies over what is there, and the panel shows its whole text.

### Whose mark, whose margin

- A mark made by **Comment** on selected text is the comment's **own**: it goes when that is resolved or deleted, and
  comes back when it is opened again. A mark that was there before stays: it was the user's. Recoloring an own mark makes
  it the user's.
- Space made for a comment goes with the last open comment on that side, if nothing else lies in it (ink, text, notes,
  also on hidden layers) and it is as wide as it was made. Space made by hand stays.

### Look

White paper, no shadow, a 2 pt bar in the mark's color, black text of 6.5 pt at most (the "A" while writing gives one comment another size): the sticky notes placed by hand stay
the prominent ones.

## The data

A comment is a [sticky note](sticky-notes.md) (a layer `Sticky note` with its paper as the first element) tied to
highlighter strokes, so the `.xopp`, the PDF with notes and Xournal++ carry it without knowing about comments. The tie is
element data (the attribute `xqt-data`; no change to upstream) under the key `xqt:comment`:

- on the paper: `{"id", "color", "resolved", "space": {"side", "before", "added"}}`;
- on each stroke of the mark: `{"id", "own"}`.

Ids are looked up within a page, so a duplicated page works. A pasted stroke belongs to no comment. Resolving moves an own
mark's strokes onto the card and hides its layer (hidden again when the file is opened: a `.xopp` does not say which
layers are hidden).

## The code

| Where | What |
| --- | --- |
| `session/Comments` | the tie, the mark at a point, the place of a card, create, resolve, delete, the space |
| `session/StickyNote` (`draw`) | the quiet look |
| `canvas/CanvasComments.cpp` | what a tap offers, writing on a card, the empty one |
| `canvas/CanvasInput.cpp` | a click of a marker tool on a mark leaves no dot |
| `shell/Annotations`, `AnnotationList.qml` | the panel and the export |
| `CommentPill.qml`, `ContextPill.qml`, `PdfTextPill.qml`, `NotePill.qml` | the offers and the card's pill |

Tests: `CommentsTest` (session), `CommentsCanvasTest` (canvas), `AnnotationsTest` (shell), `AnnotationsPanelTest` (ui).

## Good to know

- A dot of the highlighter on an existing mark is not possible any more: that tap asks instead.
- Xournal++ draws a page with space on the left with its ink shifted against the PDF ([note-space.md](note-space.md)).
- Xournal++ shows resolved cards, and drops the tie when it saves: the card is an ordinary sticky note then.
- A card dragged to another page keeps what is on it, and is not tied to its mark any more.
- Commented pages are wider than the others.
- Writing a new comment is two undo steps: its text, then the card with its mark and margin.
- Not there yet: dragging an area to comment on, a sheet for writing on phones, standard PDF comments for other apps, and
  comments of other apps with their authors and replies.

## On the device

- Tap thin underlines with the pen and with a finger: is the mark hit?
- A finger's tap on a mark offers the comment after the time of a double tap: is that too slow?
- The slide stays where it is on the screen when the margin comes and goes, also on the left.
