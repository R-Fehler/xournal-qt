# Add a page: which one

"Add a page" (the tool bar's button, ⋮ → Tools, Ctrl+N) adds a page after the current one. Which page is a choice of the
document: until it has one, the first tap asks.

## How it works

- **The first tap asks** (`AddPageMenu.qml`; a menu at the button, a sheet on a phone): same as this page, blank,
  lined, squared, dotted, from a template… ([templates.md](templates.md); it opens the template picker). The page
  chosen is added after the current one, one undo step.
- **"Use this from now on for this document"** (a check box in that menu, off at first) makes the page chosen the
  document's: from then on a tap adds it at once. By touch or pen the tap waits for a possible second one, as every
  command with options does ([toolbox.md](toolbox.md), "Options").
- **Changing it**: the button's options (a second tap, the ◢, press and hold, a right click) begin with "Which page a
  tap adds…" when the document has a choice. The menu then marks it ("Added by a tap now") with the check box on; a page
  chosen with the box on is the new choice, one with the box off is added once and ends the choice, so the next tap asks
  again. The check box alone changes nothing. A page of another kind once, without touching the choice: "Background,
  size, several pages…" or a template in the same options.
- **Ctrl+N** does what a tap does. When it asks, "Same as this page" is marked: Ctrl+N, Enter adds a page like the
  current one.
- **The page**: "Same as this page" copies the background as it is, also a page of the PDF. The papers take the current
  page's size, direction, color and texture; where that page is one of the PDF or a picture, the color and texture of
  new pages (Settings → New pages).
- **A template that is not there** (renamed, moved, or the document came without its library): a message says so, and
  the tap asks.
- **Read only**: nothing is added and nothing asked; the note about the mode switcher says why ([zen.md](zen.md)). A
  document open for reading only (replaying, a file that can't be written) says so too. A text file has no pages to add.

Not affected: the page menu's "Insert a page after this one" (a page like that one), "Add page" at the end of the page
list, and the page that comes by itself when writing reaches the end.

## Where it is kept

In the document: the attribute `xqt-add-page` of the `.xopp`'s `<xournal>` tag, written only when there is a choice, so
it is in a PDF with notes too, and goes along with copies and syncing. Values: `same`, `plain`, `ruled`, `graph`,
`dotted`, `template:library/<path>` (in the library's `Templates/`) or `template:app/<path>` (in the app-wide set).
Anything else, and a path that leads out of these folders, counts as no choice. Xournal++ ignores the attribute, and
drops it when it saves the file ([ADR 0002](../decisions/0002-upstream-seams.md)). Pages extracted into a new file do
not take the choice along.

The choice itself is not an undo step: undoing the page leaves it.

## Code

| Where | What |
| --- | --- |
| `Document::getAddPageChoice` / `setAddPageChoice` | the choice in the open document (a seam; the document's lock) |
| `qt/src/app/AppAddPage.cpp` | `app.addPage()` (adds, or false: ask), `addPageOf`, `addPageFromTemplate`, `addPageChoice` |
| `AddPageMenu.qml`, `AppButtons.qml` (`addPageTool.add`), `StickerPicker.qml` (`openToAdd`) | asking |

Tests: `qt/tests/ui/AddPageTest.cpp`, `DocumentSessionTest.thePageToAddIsSavedInTheDocument`.

## On the device

- [ ] With a finger and with the pen: a tap on "Add a page" opens the choice after the short wait, two taps open the
      options; with a choice set, a tap adds the page without feeling slow.
- [ ] On the phone: the sheet with the check box; the box is easy to hit and stays checked.
