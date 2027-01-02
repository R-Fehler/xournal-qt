# Features

One doc per user-facing feature: how it works now (behaviour, settings, files, code, tests), and at its end what only
a device can show ("On the device", walked from the [device checklist](../testing/device-checklist.md)). Why the fork is built a
certain way is in [decisions/](../decisions/README.md); what changed in a release is in
[release-notes/](../release-notes/).

## Documents and files

| Doc | What |
| --- | --- |
| [hybrid-pdf.md](hybrid-pdf.md) | the PDF with notes: its file layout, opening and saving, incremental saves, the archive PDF, PDF files mode, version history, encrypted PDFs |
| [library.md](library.md) | the library and the home screen: documents on disk, the cache and search index, sharing, search in a document, fuzzy search |
| [page-files.md](page-files.md) | pages from and to files: insert from a file, extract, split, pages as pictures |
| [add-page.md](add-page.md) | which page "Add a page" adds, a choice kept in the document |
| [templates.md](templates.md) | page templates |
| [stickers.md](stickers.md) | reusable content per library |
| [adopt-annotations.md](adopt-annotations.md) | annotations of other apps made editable |
| [links.md](links.md) | links between documents, pages and chapters |
| [navigation.md](navigation.md) | Back and Forward through files, tabs and jumps in a text |
| [bookmarks.md](bookmarks.md) | favourites (documents) and bookmarks (pages) |
| [tags.md](tags.md) | `#tags`, PDF keywords, the Tags tab |
| [todos.md](todos.md) | to-do lists of one's own, linked to documents; to-dos from Markdown task lines, the check-box stamp, the calendar |
| [quick-note.md](quick-note.md) | a new note (or a line in today's note) at once |
| [citations.md](citations.md) | looking up selected text, papers in the library, arXiv |
| [annotations-md.md](annotations-md.md) | the Annotations panel and its Markdown export |

## Writing and drawing

| Doc | What |
| --- | --- |
| [toolbox.md](toolbox.md) | the user's tools on the rail, the top bar, groups, the catalog, Zen and read only from the tools' side |
| [color-palettes.md](color-palettes.md) | colors by role |
| [pen-gestures.md](pen-gestures.md) | hold to straighten, scratch out |
| [hover-cursors.md](hover-cursors.md) | the pointer over the page, the eraser's outline |
| [groups.md](groups.md) | groups of elements |
| [sticky-notes.md](sticky-notes.md) | sticky notes as containers, cover mode, several notes at once |
| [comments.md](comments.md) | comments on marked text and areas: a card in the margin tied to its mark |
| [collections.md](collections.md) | marked passages, snips, pages and handwriting sent as cards into one PDF, each with a link to its place |
| [snip.md](snip.md) | a picture of part of a page to the clipboard |
| [curtain.md](curtain.md) | the curtain and the spotlight |
| [calculator.md](calculator.md) | the calculator beside the page: keys, real fractions, units, integrals, copying to and from notes |
| [note-space.md](note-space.md) | space for notes beside slides |
| [page-rotation.md](page-rotation.md) | turning pages |
| [canvas-rotation.md](canvas-rotation.md) | turning the view |
| [handwriting-search.md](handwriting-search.md) | handwriting read for search, copy handwriting as text |
| [audio.md](audio.md) | recordings tied to pages and strokes |
| [timeline.md](timeline.md) | when each element was made, the replay |
| [plugins.md](plugins.md) | JavaScript plugins: how a command runs, permissions, writing one, the API, from Lua |

## Markdown

| Doc | What |
| --- | --- |
| [markdown-boxes.md](markdown-boxes.md) | Markdown written on a page: drawing, formulas, emoji |
| [md-editor.md](md-editor.md) | `.md` and text files as documents, the format bar |
| [calc-cells.md](calc-cells.md) | calculating cells: `calc` code blocks with their results below them, and `js` blocks that run on request |
| [md-references.md](md-references.md) | numbered headings, figures and formulas, references, footnotes |
| [md-images.md](md-images.md) | images in Markdown |
| [obsidian.md](obsidian.md) | Obsidian vaults: what is read of Obsidian's Markdown, and what is different in a vault |
| [md-pdf.md](md-pdf.md) | text documents kept as PDF |
| [source-editor.md](source-editor.md) | The one editor for texts shown as their source: text size, settings |
| [text-changes.md](text-changes.md) | What was changed in a text since it was saved and opened: marks, undo, all changes side by side |
| [git.md](git.md) | Git in the library (prototype): commits, history, old versions, Sync with a server, conflicts, Git LFS |
| [typst.md](typst.md) | Typst files (`.typ`): the source beside its pages (Linux, needs the Rust library) |

## The window

| Doc | What |
| --- | --- |
| [adaptive-layout.md](adaptive-layout.md) | the layout for the window's size: size classes, sidebar, menus, sheets, the phone chrome, safe areas, the soft keyboard |
| [scrolling.md](scrolling.md) | the touchpad's glide on every platform, one finger keeps to one direction |
| [zen.md](zen.md) | Zen, read only, Read; the Esc/Back dispatcher |
| [reference-view.md](reference-view.md) | a second document (or the same one) beside the notes; comparing versions |
| [presenter-view.md](presenter-view.md) | presenting on a second screen |
| [dark-pages.md](dark-pages.md) | dark pages and page colors |
| [hidpi.md](hidpi.md) | fractional scaling |
| [onboarding.md](onboarding.md) | the introduction and the tutorial |

Guides for users (not developers) are in [user/](../user/).
