# The source editor

One editor for every text that is shown as its source ([ADR 0010](../decisions/0010-one-source-editor.md)). It is made for
prose with markup and the code blocks in it. **Used by**: Typst files ([typst.md](typst.md)); the source of a `.md`, beside its
pages; `.txt` and code files, filling the window ([md-editor.md](md-editor.md)); and the Markdown written beside a page
([markdown-boxes.md](markdown-boxes.md)). Formatted Markdown and text
boxes written on the page are not source: [markdown-boxes.md](markdown-boxes.md).

## The text
- Colours by language, line numbers (a tap puts the cursor on the line; errors are marked there), the line of the cursor
  tinted, long lines wrapped.
- **Text size**: Ctrl + `+` / `-` while the keys are in the text (on the pages they zoom the pages), Ctrl + the wheel, or two
  fingers. The line at the top stays in view. It is one size for all texts, and kept.

- The bracket at the cursor and its other half are marked. While the search is open **all its hits** are, as the text is now.
- **Code** between lines of ` ``` ` with a language's name has that language's colours (where the app is built with
  KSyntaxHighlighting; a text of over a million letters has none).
- **Changed lines** have a bar at the numbers, orange until they are saved, then green; what was there before is shown at a click, or all
  changes side by side: [text-changes.md](text-changes.md).
- Below the text: the line and column of the cursor, and the words and characters of the text, or of what is selected.

## Writing
- **Lists**: Enter goes on with the mark (`-`, `+`, `*`, `1.`), with the next number, and those after it count on. On an empty
  item it goes one level out, or ends the list. **Tab** before an item's text, or with items selected, makes it an item of the one
  above; Shift+Tab takes it out again. Items moved or deleted are counted again. A list that has the same number everywhere
  ("1. 1. 1.") stays so.
- **Pairs**: `(`, `[`, `{` and quotes bring their other half where there is room for it; typing that goes over it, Backspace between
  the two takes both. With words selected they go around them, as do `*`, `_`, `` ` `` and `$` in Typst. Only with a keyboard: what an
  on-screen keyboard writes stays as it is. Off in the settings.
- **An address pasted on selected words** makes them a link to it.
- **In a block of code** Enter, pairs and Ctrl+/ go by its language (`#` in Python, `--` in SQL, `<!-- -->` in HTML); there are no
  lists in it.
- **Home** goes to the line's text, again to the line's begin. **Ctrl+G** (or a tap on the line's number below the text) goes to a
  line: `12`, `12:5` with the column, `-1` the last one.
- **Ctrl+Shift+O** (or "Headings" below the text) opens the window's list of headings ([navigation.md](navigation.md),
  "Go to a heading"): of a Markdown text its headings, of a Typst document those of all its files, and while searching
  its labels and figures.
- Wrapped lines begin at the left, also those of a list: Qt's text field could move them in only by changes that would
  stand in the undo history.

- **Calculating cells** of a Markdown text get their results here too; they are one step to undo with what was typed
  ([calc-cells.md](calc-cells.md)).
- **In Markdown** also: `- [ ]` and `>` go on with Enter, and a list ends with an empty line (without it the next words would still
  be of its last item); `:smi` suggests emoji and `@` the labels of the text; Shift+Enter is a new line without a mark.

## Keys
They work while the keys are in the text, also where the window uses the same ones for something else. All can be changed in
Settings → Source editor → Keys (tap one, press the keys), and F1 lists them. **Keys as in** chooses what they start from; own
changes stay when it is changed, and win where both want the same keys.

| | VS Code and Overleaf | JetBrains |
| --- | --- | --- |
| Bold, italic, code | Ctrl+B, Ctrl+I, Ctrl+E | the same |
| Link | Ctrl+K | the same |
| Heading 1 to 3, paragraph | Ctrl+1 to 3, Ctrl+0 | the same |
| Comment; indent, unindent | Ctrl+/; Tab or Ctrl+], Shift+Tab or Ctrl+[ | the same |
| Move the line | Alt+Up / Down | Alt+Shift+Up / Down |
| Copy the line | Alt+Shift+Up / Down | Ctrl+D (down) |
| Delete, select the line | Ctrl+Shift+K, Ctrl+L | Ctrl+Y, Ctrl+W |
| New line below, above | Ctrl+Enter, Ctrl+Shift+Enter | Shift+Enter, Ctrl+Alt+Enter |
| Go to line | Ctrl+G | the same |
| Go to a heading | Ctrl+Shift+O | Ctrl+F12 or Ctrl+Shift+O |
| Next, previous change; the one here; all | Alt+F5, Alt+Shift+F5; Alt+F3; Ctrl+Alt+D | Ctrl+Alt+Shift+Down, Up; the same |
| Suggestions; where it is defined | Ctrl+Space; F12 | Ctrl+Space; F4 or F12 |
| Larger, smaller text | Ctrl + `+`, Ctrl + `-` | the same |

The commands on lines work on all lines the selection touches, each is one step of undo. Formula, lists, "undo the change at the
cursor" and "the usual text size" have no keys at first. Vim's modes are undecided ([TODO.md](../../../TODO.md)); they would come before this table.

## Settings → Source editor
Applied at once in every open editor: font (the system's monospaced, sans serif or serif one, or an installed monospaced
font), size, line numbers, marks at changed lines, wrapping (off: the text scrolls sideways), a longest line (in letters; the text then stands in the
middle of a wide window), the spaces of an indentation (a file of code goes on with those it has, or with its tabs), pairs, suggestions while typing (off: only with their key).

## Source and pages

Where there is room for a source and its pages (720 px), one button in the view pill and Ctrl+Alt+B go through: both side by side,
the source alone, the pages alone (`win.modes.sourceView`, `SourceViewButton.qml`). The source alone covers the pill, so the button is above
the source then. A `.md` has no "pages alone" there: that is the formatted text, the "Markdown source" button beside it. A Typst
review has no "source alone", as it is about its frozen pages. Kept while the window is open. On a narrow window it is one of
them at a time, with the buttons it had.
Tests: `CalcCellsUiTest.theSourceBesideItsPagesOrAlone`, `TypstUiTest.theSourceOrThePagesAlone`.

## Code
`qt/src/app/qml/SourceEditor.qml` (the editor), `SettingsEditor.qml`; `qt/src/app/SourceDocument.*` (its text and the document's
kept together, undo, commands, find), `SourceBackdrop.*` (hits and brackets behind the letters), `LineGutter.*`; `qt/src/editor` (languages, code in a text, changes of a text, typing, marks); `qt/src/shell/EditorSettings.*`
(`app.editor`; its `keys` are a `ShortcutsModel` of their own, `commandOn` finds the command for a key). A kind of file adds what it has of its own from outside, as
`TypstEditor.qml` and `MarkdownPanel.qml` do; `SourceControl` (`app.sources`, `TextPanel.qml`) has the texts that are not Typst's, `MarkdownSource` suggests
in Markdown. Tests: `-L editor`,
`SourceEditorTest.*`, `TextPanelTest.*` (`-L ui`; `XQT_EDITOR_SHOTS=<folder>` for pictures).

A key takes 3 ms (median) in a text of 200 kB and 21 ms in one of 2 MB, the largest that is edited (`TextPanelTest.bench*` with
`XQT_BENCH_TEXT=<kB>`; a laptop with 8 cores, 2026-12-29).

## On the device
- [ ] A `.txt` and a `.md`'s source with fingers and the on-screen keyboard: put the cursor, select, copy, scroll; the format bar above
  the keyboard; the pen's taps. (Then the typing of source on the pages goes.)
- [ ] Two fingers on the text change its size, one finger scrolls it (tablet, phone).
