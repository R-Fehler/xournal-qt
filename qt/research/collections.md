# Collections: marked passages and pictures sent to one place (design, 2027-01)

> **Steps 1 and 2 are built** (links to a place: [links.md](../docs/features/links.md); the card:
> [collections.md](../docs/features/collections.md)); the rest is not. This is the design
> worked out with the author on 2027-01-01. "Agreed" is what the author decided or said yes to; "New here" (at the end) lists what was filled in while
> writing this down and was not talked about yet. Once it is built, how it works goes into
> a feature doc of its own, and this file goes.

Reading several documents, one marks passages, figures and handwriting in each. A **collection** is a PDF that gathers
them as movable cards, each with a link to the exact place it came from, for writing something of one's own later.

It is for **capture only**. Drafting needs no logic of ours: what was used or thrown out is struck through or marked by
hand in the collection. A card is a copy made once; it does not follow its source.

## A session, start to end

1. In paper A a sentence is selected and **Send** tapped. No collection is active, so the choices open; "New
   collection" makes `Collections/Collection 1.pdf`. The sentence is highlighted in A. The collection gets the heading
   "Paper A" and a card with the quote. The reader stays in A; a message says "Added to Collection 1", with **Undo** and
   **Show**.
2. A figure of A is snipped. The snip's message offers **Send to Collection 1**; one tap adds a card with the picture.
3. Paper B is opened and two passages are sent. The collection gets the heading "Paper B" and two cards.
4. The collection's coloured tab is opened. Thoughts are written on the cards with the pen, cards are dragged about,
   **Tidy up** closes the gaps. A tap on a card's link opens the paper at the passage.
5. While drafting elsewhere, cards are copied or read from, and struck through once used.

## What can be sent

| Marked | How | On the card |
| --- | --- | --- |
| PDF text | select it, **Send** in the selection's pill | the quote, the source link |
| A mark that is there: highlighted, underlined or struck through text, with or without a comment | tap the mark, **Send** | the quote, the comment's text below it |
| Lines or areas marked freehand with the highlighter | tap the mark, **Send** | the text below the mark; without text there, a picture of the marked area |
| An area (figure, table, formula) | the **snip** tool as it is, rectangle or lasso; its message "Copied picture" gets **Send to …** | the picture, a lasso's see-through outside its shape |
| A whole page | **Send page** in the page menu (sidebar, page grid); the message of "Copy page as image" gets **Send to …** too | a picture of the page with everything written on it |
| Handwriting, a selection of elements | **Send** in the selection's pill | a picture of that part of the page |

Every card has its source in its footer ("The card", below).

- **A page that should stay a page** (sharp at every zoom, its text selectable) is copied in the page grid and pasted into
  the collection, as between any two documents; it is no card then, and has no link.
- **The source is highlighted** when PDF text is sent, in the highlighter's current colour, as "Comment" on selected text
  does. A mark that is there already stays as it is.
- **A document that is read only is not changed**: sending works, without the highlight.
- **Lines drawn with the pen** (an underline, a circle) are handwriting, not marks: they are selected and sent as such, as
  a picture with the text they mark in it.
- **A snip needs the extra tap.** Snips are used for ordinary copying too, so they never go to the collection by
  themselves. The picture is on the clipboard either way.

## Where Send goes

**One collection is active** in the running app; there can be any number of collection files. A tap on Send uses the
active one. A long press (or the ◢, or a tap while none is active) opens the choices:

1. **The active collection**, by name
2. **New collection**: `Collections/Collection <n>.pdf` at the top of the library (the first free number), made at once
   without a dialog. It is renamed like any document, for example from its tab's menu.
3. **New collection elsewhere…**: a save dialog
4. **Existing PDF…**: any PDF; cards go onto new pages after its last one
5. **Copy with source**: the card on the clipboard, to place by hand

2 to 4 make that file the active collection. 5 does not change which one is active.

`Collections/` is a fixed English name like `Inbox/` and `Stickers/`, made on first use. A collection is always a PDF
with notes, also where documents are kept as Xournal++ files.

**Showing which one is active.** The active collection's tab is narrow and coloured and always visible beside Home, with
the full name as its tool tip. The menu of any PDF's tab has **Collect here**; closing the coloured tab stops
collecting. There is no other indicator. On a phone, without a tab strip, the Send button carries the colour and the
message names the collection.

## The card

**A card is a sticky note** ([sticky-notes.md](../docs/features/sticky-notes.md)), as a comment's card is one
([comments.md](../docs/features/comments.md)).

```
┌──────────────────────────────────────────────┐
┃ The gain balances model and       │  free,   │
┃ measurement.                      │  for the │
┃                                   │  pen     │
┃ Kalman lecture · p. 12            │          │
└──────────────────────────────────────────────┘
  ↑ bar in the highlight's colour     (no line is drawn between the two)
```

- **Look:** white paper, the sticky note's edge and soft shadow (so it looks like something to move), a bar in the
  highlight's colour. Pastel colours from the note's pill, for example to mark what was used; white is added to them.
- **Size:** as wide as the page between its margins, as high as its content. Text and picture take about the left two
  thirds; the right third is free for the pen. What is written on a card moves with it.
- **The quote** is the note's Markdown text and can be edited. A picture lies in its place.
- **The footer**, small and grey at the card's bottom: the source's title and the page. It is the link to the exact
  place: `[Kalman lecture · p. 12](../Lectures/kalman.pdf#page=12&pdfpage=12&rect=…)`. It is a text of its own, so editing
  the quote never breaks it, it is printed, and it still names the source where the link leads nowhere (the collection
  given to someone without the papers). The popup of the tapped link names the file.

Why not plain Markdown boxes: a rectangle or lasso takes ink or boxes, and a group cannot hold both (they lie in
different layers), so a pen note beside a quote would stay behind when the quote is moved.

The price: in Xournal++ every card is a layer in the layer list, as every sticky note is.

## Headings

A heading with the source's title (the PDF's own title where it has a good one, else the file name) is put before a card
**when its source differs from the last card's** in the collection. Collecting from one document gives one heading.
Going back to an earlier document gives its heading again. Headings are Markdown boxes, so the contents sidebar lists
them.

Below the title, small and grey, is the file's name: a title guessed from a PDF can be wrong, a file name can be looked
up. Headings structure the collection, footers say where a card is from; so a card moved below another heading, or
pasted into another document, still says it.

## Where the next card lands

**Below the lowest thing on the last page**, ink included. If it does not fit there, on a new page. Nothing that is
there is moved or covered. A heading never stays alone at the bottom of a page.

## Moving cards

- **By hand** (the default): a card is dragged anywhere, also onto another page, as a sticky note is today.
- **Tidy up**, a command: the cards and headings are stacked again in reading order (by page, then from top to bottom),
  with even gaps, over as many pages as they need. One undo step.
- **Later, a toggle "Keep in order"**, per collection, off by default: while a card is dragged a line shows where it
  would go, and on letting go the others make room once. It uses Tidy up's logic. Not built: cards that move aside live
  during the drag.

Loose ink (written on the page, not on a card) is never moved by the app; cards are placed around it.

## Copying and pasting

"Copy with source" and copying cards out of a collection go by the same rule: **the link works where it is pasted.**

| Pasted into | Gives |
| --- | --- |
| a page of the app | the card |
| a `.md` or a text being written | the quote as Markdown with its link; a picture is saved with the document as pasted pictures are |
| another app | the quote with a `file://` link; a picture alone for a snip |

Relative links are written anew for the folder of the document pasted into, as "Copy link" does today. They go on working
as long as the source is on the same computer (or in the same synced folder); several cards copied together keep
theirs too. A picture on a card is part of the card and always comes along.

## Undo

- **Undo in the message** removes the card (with its heading and page, if they were made for it) and the highlight.
- **Ctrl+Z** on the Send does the same from either document, and redo brings both back.
- If the card was changed meanwhile, or there are newer steps in the other document, only the document in hand is undone,
  so no note written on a card is lost.

## Saving, and what can go wrong

- The collection is saved in the background after each Send, unless it has other unsaved changes: then the card is one
  more of them. The source is saved as usual, by the user.
- A collection that is not open is opened as its coloured tab, behind the document being read.
- **A source without a file** (a new document, never saved): there is no path to link to. Send offers **Save first** or
  **Send without a link**.
- **A source moved later**: the link is found again as all links are ([links.md](../docs/features/links.md)).
- **The collection is gone, or cannot be written** (moved, read only, password not given): nothing is lost silently; a
  message says so and the choices open.

## What is there, and what is new

Checked in the code on 2027-01-01.

| Part | There | New |
| --- | --- | --- |
| The card | `sticky::makeNote`, `draw`, moving, `NotePageUndoAction` (to another page); white paper, the bar and growing with the content from `session/Comments` | Built ([collections.md](../docs/features/collections.md)): `session/CollectedCard`. The source is only in the footer's link, not in the paper's data too, so there is nothing to go stale. New cards with a picture come with the snips (step 6) |
| Marking the source | `CanvasView::commentSelectedText` (highlight and card as one step, `UndoGathering`) | the same for Send, across two documents |
| Marks that are there | `comments::markAt` finds the mark tapped; the Annotations panel reads the text below highlighter strokes | the two together, for one mark |
| Pictures | snips by rectangle and lasso, `snip::Source` (title, link, page, area); "Copy page as image" | the button in the messages, "Send page" |
| Links | `links::Place::rect`, `AppController::jumpToPlace` | Built: `rect=` in the link format (`DocumentLinks::linkToPlace` makes it), followed into another document and the reference, marked for a moment |
| Clipboard | a note, several notes with elements | Built: a copied note keeps its elements' data, links are written anew on pasting (`session/MarkdownLinks`). Left for "Copy with source": the quote with its link as text, for a `.md` and other apps |
| Tab | `TabManager`, the tab's menu, tabs reopened at the next start | the active collection, the narrow coloured tab |
| Undo over two documents | each has its own history | the tie between the two steps |

`rect=` is in points of the **PDF page** where the page shows one, so it stays right when space for notes is added at
the left or top; else in points of the page. Other viewers ignore it and go to the page.

## Order of building

One block, `qt/collections`; each step a commit with its tests, usable by itself.

1. **Links to a place** (built): `rect=` written, read and followed, also into another document and the reference, the place
   shown for a moment. Useful without the rest.
2. **The card** (built): data, look, text width, height; the clipboard keeps the data and writes links anew.
3. **Send selected text** to a new or existing collection: the choices, the placing, the headings, the highlight, the message.
4. **The active collection**: the coloured tab, "Collect here", the phone's button, remembered over a restart.
5. **Undo over both documents.**
6. **Snips, whole pages, existing marks with their comments, handwriting**; "Copy with source".
7. **Tidy up.**

Later: "Keep in order"; the cards of a collection laid out on one large page (A0) to group and connect with the pen;
handwriting sent as text; marks gathered from a whole folder or tag.

## New here: to check

Filled in while writing; each can be changed without touching the rest.

1. **A quote too long for the rest of the page** goes to a new page; one longer than a whole page is split into several
   cards with the same link.
2. **The bar of a snip or handwriting**, which has no highlight, has the highlighter's current colour.
3. **Handwriting is sent as a picture**, with the page below it as the Annotations panel shows it, not as ink that can be edited.
4. **New pages are plain A4**, upright, also after a PDF of slides.
5. **Tidy up** moves only cards and the headings Send made. Sticky notes and texts of one's own stay, like loose ink.
   Pages left empty at the end go.
6. **Send has no key yet.** A free one is chosen when it is built, changeable like the others.
7. **The active collection is remembered** and its tab is there again at the next start.

## On the device (once built)

- Is Send easy to hit in the pill on a phone, and is the long press found?
- Are two thirds for the text and one for the pen right on a tablet held upright?
- Does a page full of cards read well, on screen and printed?
- The collection in other PDF viewers: cards, pictures, links.
