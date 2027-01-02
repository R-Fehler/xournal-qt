# Collections

Passages, pictures and handwriting taken from documents, as movable cards in one PDF, each with a link to the exact
place it came from. The design, and what is not built yet, is in [research/collections.md](../../research/collections.md):
so far there is the card and what it does on a page; nothing in the app makes one yet.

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

## Copying a card

A copied card is a card where it is pasted, and **its link leads to the source from there too**: into another document, in
another folder, several cards at once. In a document that has no file yet the path is absolute. On a page narrower than
the card it gets narrower and higher. The same holds for the links in every copied sticky note, Markdown box and link
marker ([links.md](links.md), "Copied texts").

## The data

Element data (`Element::getData`, the attribute `xqt-data`) under the key `xqt:collected`: on the paper
`{"color": "#ffd000"}` (the bar), on the footer `{"footer": true}`. The footer is an inline Markdown text
(`session/InlineMarkdown.h`) whose links look like its text (`xqt:quiet-links`, `md::Style::quietLinks`). The source is only
in the footer's link, so renaming or moving the source ([links.md](links.md), "Keeping links working") keeps it right.
Xournal++ shows a layer with a rectangle and two texts, the footer as its Markdown source, and drops the data when it
saves: the card is an ordinary sticky note then.

## The code

- `session/CollectedCard.*`: what a card is, `make`, the height, the footer's place (`layOut`, called by
  `sticky::applyLook` whenever the size changes), `grow` and `fit` while and after the quote is written.
- `session/MarkdownLinks.*`: the links of a text written for another document (`links::carried`), the copied document's
  file on the clipboard (`application/x-xournal-qt-document`).
- `sticky::draw` draws the bar; `sticky::textWidth(note, look)` is the width of a note's text, card or not;
  `CanvasView::commentWritingStarts` / `cardWritingEnds` (`CanvasComments.cpp`) tell when a card is written on.

Tests: `CollectedCardTest`, `MarkdownLinksTest` (session), `CollectedCardCanvasTest` (canvas).

## On the device

- Does a page of cards read well, on the screen and printed: the grey footer's size, the bar, the shadow?
