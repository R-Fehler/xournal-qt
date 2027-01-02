# Collections

Passages, pictures and handwriting taken from documents, sent as movable cards into one PDF, each with a link to the
exact place it came from. For collecting only: what is made of it is written elsewhere, by hand. The design and what may
come later are in [research/collections.md](../../research/collections.md).

## Sending

**Send** is in the pill of whatever is selected or marked, in the page menu and in the message after a copied picture. The
key is Ctrl+Alt+K (Settings → Shortcuts) for what is selected.

| From | On the card |
| --- | --- |
| selected PDF text | the quote; the source gets a highlight in the highlighter's colour (none where the document is read only) |
| a tapped mark (highlight, underline, strike-through), or the comment on it | the text below it, and **the comment's text** under the quote; over no text, a picture of the marked area |
| a [snip](snip.md), rectangle or lasso: **Send to …** in its message | the picture, see-through outside a lasso |
| selected handwriting and elements | a picture of that part of the page, with what is below |
| a page: page menu → Send page, or **Send to …** after "Copy as an image" | a picture of the page with everything on it (of several selected pages: the one the menu is on) |

A snip or a copied page never goes by itself: it is on the clipboard, and sending it is one tap more. The bar of what has
no highlight is in the highlighter's colour.

**Where it goes.** A tap sends to the **active collection**. Held, right-clicked, or while none is active, the button opens
the choices:

- the active collection, by name
- **New collection**: `Collections/Collection <n>.pdf` in the library, made at once
- **New collection elsewhere…**: a PDF anywhere (one that is there already is not replaced: the cards go into it)
- **Existing PDF…**: the cards go onto new pages after its last one
- **Copy with source**: nothing is sent; the card is on the clipboard (below)

All but the last make that file the active collection. There is one active collection for the running app, in all its
windows; any number of files can be collections. It is remembered, and follows when it is renamed or moved.

**The message** names the collection and offers **Undo** and **Show** (the card, in the collection). The document being read
stays in front: a collection that is not open is opened as a tab behind it.

**Saving.** The collection is saved in the background after each Send, unless it has other changes that are not saved: then
the card is one more of them. The source is saved as always, by the user.

**A document without a file** has nothing a link could lead to: **Save first…** or **Send without a link**. A collection that
is gone, protected or cannot be written is said so, and the choices open; nothing is marked then.

## The collection's tab

The active collection's tab is beside Home: narrow, in the collections' colour, with the name as its tool tip, also while
the file is not open (a click opens it). Its menu (right click, hold) has Tidy up, Rename, Stop collecting and Close;
closing it stops collecting. **Collect here** in the menu of any PDF's tab makes that one the active collection. On a phone
there is no tab strip: there the Send button has the colour, and the message names the collection.

## On the collection's pages

- **The next card goes below the lowest thing on the last page**, ink included; where it does not fit, on a new page (A4,
  plain). Nothing that is there is moved or covered, and no card goes onto a page of a PDF.
- **A heading** is put before a card whose source is not the last card's: the title (the PDF's own where it has a good one,
  else the file's name), and the file's name below, small and grey. It is never alone at the end of a page. Headings are
  Markdown texts, so the contents sidebar lists them.
- **A quote longer than a page** is several cards with the same link. A picture larger than a page is made smaller.
- **Tidy up the cards** (the tab's menu; ⋮ → Document) stacks the cards and headings again in reading order with even gaps,
  over as many pages as they need. Everything else stays where it is, with the cards placed around it: loose ink, sticky
  notes and texts of one's own. Pages left empty at the end go. One undo step.

## Undo

A Send is one step in both documents. Ctrl+Z in either takes back the card (with its heading and page, if they were made for
it) and the highlight; redo brings both back. If something newer was done in the other document, that one stays as it is,
so nothing written on a card is lost. What was sent without a highlight (pictures, marks) is a step of the collection only.
The message's Undo does the same.

## The card

```
┌──────────────────────────────────────────────┐
┃ The gain balances model and       ·  free,   │
┃ measurement.                      ·  for the │
┃ Kalman lecture · p. 12            ·  pen     │
└──────────────────────────────────────────────┘
```

A card is a [sticky note](sticky-notes.md): it is moved, written on, selected, coloured, copied and deleted as one, and
what is on it goes along. What is different:

- **Look:** white paper with the note's edge and shadow, and a bar in the highlight's colour at the left. The note's pill
  gives the paper another colour; the bar stays. A card's colour does not become the next sticky note's.
- **The quote** is the note's Markdown text, in the left two thirds of the card. The rest is free for the pen; no line is
  drawn between the two.
- **The footer** at the bottom, small and grey, names the source and the page and is the link to the exact place
  (`[Kalman lecture · p. 12](../Lectures/kalman.pdf#page=12&rect=…)`, [links.md](links.md)). It is a text of its own, so
  changing the quote never breaks it. It is not selected or edited with what is on the card.
- **Height:** as high as its content. While the quote is written the card grows; afterwards it is as high as its content
  again, unless it was made higher by hand. At the end of the page it moves up. The text and the new height are one undo
  step. Cards below do not make room.
- **The handle** does not make a card smaller than its quote and footer need. Made narrower, the quote flows and the card
  gets higher.
- **A picture** is between the quote and the footer, as large as it was in its document, or as wide as the text.

## Copying a card

A copied card is a card where it is pasted, and **its link leads to the source from there too**: into another document, in
another folder, several cards at once. In a document that has no file yet the path is absolute. On a page narrower than
the card it gets narrower and higher. The same holds for the links in every copied sticky note, Markdown box and link
marker ([links.md](links.md), "Copied texts").

**Copy with source**, or a copied card, pasted

- onto a page is the card,
- into a Markdown text (a `.md`, a box) is the quote with its link, and the picture saved as pasted pictures are,
- into another app is the quote with a `file://` link, or the picture of a card that has one.

## The data

Element data (`Element::getData`, the attribute `xqt-data`) under the key `xqt:collected`: on the paper
`{"color": "#ffd000"}` (the bar), on the footer `{"footer": true}`,
on a picture `{"picture": true}`, on the texts of a heading `{"heading": true}`. The footer is an inline Markdown text
(`session/InlineMarkdown.h`) whose links look like its text (`xqt:quiet-links`, `md::Style::quietLinks`). The source is only
in the footer's link, so renaming or moving the source ([links.md](links.md), "Keeping links working") keeps it right.
Xournal++ shows a layer with a rectangle and two texts, the footer as its Markdown source, and drops the data when it
saves: the card is an ordinary sticky note then.

The active collection is in the settings (`xournalQt` / `activeCollection`).

## The code

- `session/CollectedCard.*`: what a card is, `make`, the height, the places of picture and footer (`layOut`, called by
  `sticky::applyLook` whenever the size changes), `grow` and `fit` while and after the quote is written, `markdownOf`.
- `session/Collection.*`: `append` (place, heading, new page, splitting) and `tidyUp`, each one undo step.
- `session/TiedUndo.*`: one action on the undo stacks of two documents.
- `session/MarkdownLinks.*`: the links of a text written for another document (`links::carried`), the copied document's
  file on the clipboard (`application/x-xournal-qt-document`).
- `canvas/CanvasCollect.cpp`: what is taken from a canvas (`CanvasView::takeSelectedText`, `takeMark`, `takeSelection`).
  `annotations::markText` (shell) reads the text below one mark.
- `app/CollectControl.*` (`app.collect`, one per window): sending, opening and saving the collection, the messages;
  `app/ActiveCollection.*` (one per process): which file it is. `app/PagePictures.*` draws the pictures off the UI thread.
- QML: `SendButton`, `SendMenu` (one per window: the choices, dialogs and messages), `CollectionTab`.
- `sticky::draw` draws the bar; `sticky::textWidth(note, look)` is the width of a note's text, card or not;
  `CanvasView::commentWritingStarts` / `cardWritingEnds` (`CanvasComments.cpp`) tell when a card is written on.

Tests: `CollectedCardTest`, `CollectionTest`, `TiedUndoTest`, `MarkdownLinksTest` (session), `CollectedCardCanvasTest`
(canvas), `CollectUiTest`, `CollectPhoneTest` (ui).

## On the device

- Does a page of cards read well, on the screen and printed: the grey footer's size, the bar, the shadow?
- Is Send easy to hit in the pill on a phone, and is holding it found?
- Are two thirds for the text and one for the pen right on a tablet held upright?
- The collection in other PDF viewers: cards, pictures, links.
