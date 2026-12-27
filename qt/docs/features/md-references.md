# Numbers, references and footnotes in Markdown

A text can number its headings, figures, tables and formulas, refer to them and carry footnotes. The syntax is
[Pandoc](https://pandoc.org/MANUAL.html)'s and [pandoc-crossref](https://lierdakil.github.io/pandoc-crossref/)'s, so a
file written here is numbered the same by them. Related: [markdown-boxes.md](markdown-boxes.md) (drawing, pages),
[md-editor.md](md-editor.md) (writing), [md-images.md](md-images.md), [links.md](links.md) (following links).

## What is written

| Written | Drawn |
| --- | --- |
| `numbersections: true` in the front matter (`---` … `---` at the very start) | headings with "1", "1.1", …; `{-}` or `{.unnumbered}` after a heading leaves it out |
| `# Introduction {#sec:intro}` | the heading, without the braces |
| `![A gear](gear.png){#fig:gear}`, alone in its paragraph | the picture, "Figure 1: A gear" centered below it |
| `![A gear](gear.png)`, alone in its paragraph | the picture, "A gear" centered below it |
| `$$E = mc^2$$ {#eq:energy}` | the formula, "(1)" at the right margin |
| `: Loads {#tbl:loads}` in the paragraph before or after a table (`Table: …` too) | "Table 1: Loads" where it is written |
| `@fig:gear`, `@eq:energy`, `@tbl:loads`, `@sec:intro` | "fig. 1", "eq. 1", "tbl. 1", "sec. 1" |
| `@Fig:gear` | "Fig. 1" (at the beginning of a sentence) |
| `[@fig:gear; @fig:shaft]` | "figs. 1, 2" |
| `[-@fig:gear]` | "1", for words of one's own: `Abb. [-@fig:gear]` |
| `text[^1]` and, anywhere below, `[^1]: The note.` | a small raised number; the note where it is written, below a short line |
| `[the model](#sec:model)`, `[the model](#the-model)` | a link in the text; a heading has the id Pandoc (and GitHub) gives it |

- Only a figure, formula or table **with a label** is numbered.
- A picture alone in its paragraph has its alt text as a caption, as Pandoc makes a figure of it (`implicit_figures`).
  Without one: `![](gear.png)`, or a `\` right after the picture (`![A gear](gear.png)\`). A picture in a line of text,
  in a list without blank lines, in a link or in a `<figure>` gets none either. While a picture is missing or not
  loaded, its place shows the alt text already, and there is no caption below.
- A reference to a label that is not there is drawn in red as it is written. `@` and any other word (`@miller2020`: a
  citation, later) stays text, as does an e-mail address.
- The names are pandoc-crossref's defaults, in English, until others are set (below). Its settings in a front matter
  (`figPrefix`, …) are not read.
- Footnotes are numbered in the order of their marks. Notes are best written at the end of the text: that is where the
  bar's button puts them, and where they appear.
- The block with the cursor shows its Markdown; the front matter is shown only while the cursor is in it. It is found
  by the search as before.

## Writing

- **After `@`** the labels of the text are offered as emoji are after `:` ("fig. 3  A gear"), on the page and in the
  source panel. Typing on narrows them by their label or by the words of the caption; Up / Down, Enter or Tab or a tap
  choose, Escape closes the list. A label typed whole closes it.
- The formatting bar's **Footnote** (in *Insert* on a narrow bar) puts a mark at the cursor and begins its text at the
  end of the text; the cursor is there. The marks are drawn 1, 2, 3 whatever is written in them, so nothing needs
  renumbering.

## Names of one's own

**Settings → Markdown** has a field for each name: one and several of figures, tables, equations and sections (`fig.`,
`figs.`), and the word before the number in the caption of a figure and a table (`Figure`, `Table`). An empty field is the
default. `@Fig:gear` begins with a capital letter of the same name.

The names are a setting of the app, not of the text: open documents show them at once and do not count as changed, the
`.md` keeps `@fig:gear`, and Pandoc shows its own names. A PDF with notes has the names of its last save. The pages of
an open text are not broken anew for them, only when it is edited or opened again. The command line has the defaults.

## Following

A tap on a reference, a footnote's mark or a link to a label works as a link to a document does
([links.md](links.md)): the popup names the place ("Figure 3: A gear", the footnote's text), then the canvas goes
there, and Back comes back. The number in front of a note leads back to where it is used first. A PDF with notes
carries the links as links inside the document, which other viewers follow; saved again, a link whose place moved is
written anew. Search, copy and export find the text as it is drawn or as it is written, as elsewhere; **Export as
Markdown** gives the source.

## How it works

- `md::refs::resolve` (`MdReferences.cpp`) goes over the parsed text (`md::Document`), gives the numbers and puts them
  into runs. A run whose text is not as long as its source stands for all of it, as an entity's does, so the cursor,
  the search and the selection need nothing new.
- **Several pages.** Every page's box is a text of its own, drawn from that text alone (on any thread, in any order;
  [markdown-boxes.md](markdown-boxes.md), "Flowing onto pages"). So `md::paginate` counts over the whole text and gives
  a page what it can not know in the comment it begins with: `num=` (how many headings, figures, formulas, tables came
  before, whether headings are numbered) and `ref=` (the numbers of the labels it refers to). The first page gets such
  a comment, `<!-- xqt:doc … -->`, only when the text goes on to a second page and uses references. `md::join` takes
  them out: the `.md` never has them.
- While writing, a page is only laid out again when its text or the numbers it was given changed.
- `Anchors` (`TextDocument.h`) finds the place of a label on the pages, for links in the app and in the PDF
  (`/GoTo` with the page and the height).

## Not yet

- Citations (`[@key]`) and a `.bib` file; names set in the front matter; several labels of one figure (subfigures); a
  footnote of several paragraphs, or `^[an inline one]`; `{width=50%}` after a picture (read and left out).
- The numbers in the outline and the chapters of the sidebar.
- A PDF exported without notes ("Export as PDF" of a `.xopp`) has the numbers as text, but no links, as for web links.
- Tables of contents and lists of figures.

## Code

| File | What |
| --- | --- |
| `qt/src/markdown/MdReferences.*` | numbers, references, footnotes, the completion's labels |
| `qt/src/markdown/MdPaginate.cpp` | the numbers a page is given |
| `qt/src/markdown/MdLayout.cpp` | numbers of headings and formulas, captions, notes |
| `qt/src/session/TextDocument.*` (`Anchors`), `HybridPrepare.cpp`, `HybridCommon.cpp` | places of labels, links in the PDF |
| `qt/src/shell/DocumentLinks.cpp`, `qt/src/app/AppLinks.cpp` | following |
| `md::refs::Names`, `SettingsModel::applyReferenceNames`, `qml/SettingsMarkdown.qml` | the names (keys `refFigure`, `refFigures`, `captionFigure`, … in the `xournalQt` part of the settings) |
| `qt/src/canvas/EmojiCompletion.*`, `qt/src/quick/EmojiNames.*`, `qml/EmojiSuggestions.qml` | the list after `@` |
| `qt/tests/markdown/MdReferencesTest.cpp`, `MdFormatTest.cpp`, `EmojiEditingTest.cpp`, `HybridPdfTest.cpp`, `DocumentLinksTest.cpp`, `SettingsModelTest.cpp` | the tests (`XQT_MD_REFERENCES_SHOTS=<folder>` draws a paper to look at) |

## On the device

- [ ] A small footnote mark can be hit with a finger.
- [ ] Android: with a word being composed by the keyboard, a label chosen after `@` replaces it whole.
