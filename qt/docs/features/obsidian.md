# Obsidian vaults

A folder of notes kept with Obsidian opens in the library as any folder of Markdown files does. This page says what of
Obsidian's Markdown is shown, and what is different in a vault. Related: [links.md](links.md) (wiki links),
[md-images.md](md-images.md), [markdown-boxes.md](markdown-boxes.md), [md-editor.md](md-editor.md).

## What is read everywhere

Read after md4c, which stays as it is (`md::obsidian::resolve`, `qt/src/markdown/MdObsidian.*`), so in every `.md` and
Markdown box:

- `![[figure.png]]`, `![[figure.png|200]]`, `![[figure.png|200x100]]`, and the sizes in `![alt|200](figure.png)`: a
  picture, as wide as written (pixels; 0.75 pt each), never wider than the column. In a line of text a picture with a
  size has that size instead of the line's height, and `![[figure.png]]` on a line of its own right below text (no empty
  line between, as vaults often have it) is as big as it is, on a line of its own.
- `![[Note]]`, `![[Note#Heading|text]]`, `![[lecture.pdf]]`: a link to the document; alone in its paragraph, a card with
  the link. The note's text is not shown in its place: a page is drawn from its own text alone.
- `> [!warning] Title`: a callout in its colour, also GitHub's alerts (`> [!NOTE]`). Always open (`-` and `+` after the
  type mean nothing), as `<details>` is: a page cannot fold. Any other type looks like a note.
- `==highlighted==`, drawn as `<mark>`. Text like `a == b` stays.
- `[[Note#^id]]` leads to the block with that id ([links.md](links.md)).

## What is different in a vault

A **vault** is a folder with `.obsidian` in it (`Vault::of`, `qt/src/session/Vault.*`: the closest one above the file).
Everywhere else nothing of this happens. Nothing in `.obsidian` is ever written; of `app.json` five settings are read.

- **Pictures by name**: `![[figure.png]]` is found wherever it is in the vault (`Vault::find`: the path from the vault's
  folder, else the file of that name with the shortest path). The vault's files are listed when a picture is asked for that
  is not beside the note, and again, at most every 10 s, when one is not found. PDFs with notes and `.xopp` files carry such
  pictures as any other.
- **New pictures** (pasted, dropped, picked) go into the folder the vault's settings say ("Default location for new
  attachments", `attachmentFolderPath`; the vault's folder if there is none), not into `name.assets`. They are written
  `![[image-….png]]`, or `![](path)` if the vault is set to Markdown links (`useMarkdownLinks`). "Remove unused images…"
  offers nothing in a vault: other notes may use them.
- **`%%comments%%`** and the **ids of blocks** (`^id` at the end of a paragraph, or alone below a block) are not drawn.
  They are in the text and are seen while their block is written. A `%%` that is not closed in its paragraph hides what
  follows only if the paragraph begins with it. A page's slice says in its first line that it is in a vault
  (`<!-- xqt:doc vault -->`), and only where it has something to hide.
- **A single line break** is shown as one, as Obsidian does, unless the vault is set to "Strict line breaks"
  (`strictLineBreaks`): then, and everywhere else, it is a space, as Markdown has it. Only the drawing differs: Enter writes
  what it always does ([md-editor.md](md-editor.md)), a line break every program shows. A page's slice with such lines says
  so in its first line (`lines`). A text wrapped at a fixed width has short lines in a vault, as in Obsidian.
- **Links** are typed and written as `[[name]]` ([links.md](links.md), "Typing a link"), or as Markdown links if the vault
  is set to them. A note made for a link goes where the vault's settings say ("Default location for new notes",
  `newFileLocation`, `newFileFolderPath`).
- **A notice** when a note is opened that has something Obsidian draws and the app shows as its source only: code blocks
  of Dataview, Mermaid, Tasks, Bases, Excalidraw and queries, embedded audio and video
  (`md::obsidian::notShown`). Once for each kind and vault while the app runs; it asks nothing, as the text is kept
  byte for byte. Other plugins' syntax is not known to it.

## Not built

- Live embeds of notes, Dataview, Mermaid, Canvas, Bases, the graph, folding, daily notes and templates with
  `{{placeholders}}`.
- A wiki link of more than 100 bytes stays text (a limit of md4c).

## Tests

`MdObsidianTest` (`-L markdown`), `VaultTest` (`-L session`), `MarkdownPicturesTest.inAVault…` (`-L canvas`),
`LinkSuggestionsTest` (`-L shell`), `DocumentLinksTest` (`-L ui`).

## On the device

- [ ] A real vault on the phone: the first picture found by its name does not hold up the page noticeably.
- [ ] The list after `[[` is usable with the on-screen keyboard open.
