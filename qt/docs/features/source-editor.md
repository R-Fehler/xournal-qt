# The source editor

One editor for every text that is shown as its source ([ADR 0010](../decisions/0010-one-source-editor.md)). It is made for
prose with markup and the code blocks in it. **Used by**: Typst files ([typst.md](typst.md)). Formatted Markdown and text
boxes written on the page are not source: [markdown-boxes.md](markdown-boxes.md).

## The text
- Colours by language, line numbers (a tap puts the cursor on the line; errors are marked there), the line of the cursor
  tinted, long lines wrapped.
- **Text size**: Ctrl + `+` / `-` while the keys are in the text (on the pages they zoom the pages), Ctrl + the wheel, or two
  fingers. The line at the top stays in view. It is one size for all texts, and kept.

## Keys
They work while the keys are in the text, also where the window uses the same ones for something else. All can be changed in
Settings → Source editor → Keys (tap one, press the keys), and F1 lists them. **Keys as in** chooses what they start from; own
changes stay when it is changed, and win where both want the same keys.

| | VS Code and Overleaf | JetBrains |
| --- | --- | --- |
| Bold, italic, code | Ctrl+B, Ctrl+I, Ctrl+E | the same |
| Heading 1 to 3, paragraph | Ctrl+1 to 3, Ctrl+0 | the same |
| Comment; indent, unindent | Ctrl+/; Tab or Ctrl+], Shift+Tab or Ctrl+[ | the same |
| Move the line | Alt+Up / Down | Alt+Shift+Up / Down |
| Copy the line | Alt+Shift+Up / Down | Ctrl+D (down) |
| Delete, select the line | Ctrl+Shift+K, Ctrl+L | Ctrl+Y, Ctrl+W |
| New line below, above | Ctrl+Enter, Ctrl+Shift+Enter | Shift+Enter, Ctrl+Alt+Enter |
| Suggestions; where it is defined | Ctrl+Space; F12 | Ctrl+Space; F4 or F12 |
| Larger, smaller text | Ctrl + `+`, Ctrl + `-` | the same |

The commands on lines work on all lines the selection touches, each is one step of undo. Formula, lists and "the usual text
size" have no keys at first. Vim's modes are undecided ([TODO.md](../../../TODO.md)); they would come before this table.

## Settings → Source editor
Applied at once in every open editor: font (the system's monospaced, sans serif or serif one, or an installed monospaced
font), size, line numbers, wrapping (off: the text scrolls sideways), a longest line (in letters; the text then stands in the
middle of a wide window), the spaces of an indentation, suggestions while typing (off: only with their key).

## Code
`qt/src/app/qml/SourceEditor.qml` (the editor), `SettingsEditor.qml`; `qt/src/app/SourceDocument.*` (its text and the document's
kept together, undo, commands, find); `qt/src/editor` (languages, changes of a text, marks); `qt/src/shell/EditorSettings.*`
(`app.editor`; its `keys` are a `ShortcutsModel` of their own, `commandOn` finds the command for a key). A kind of file adds what it has of its own from outside, as `TypstEditor.qml` does. Tests: `-L editor`,
`SourceEditorTest.*` (`-L ui`; `XQT_EDITOR_SHOTS=<folder>` for pictures).

## On the device
- [ ] Two fingers on the text change its size, one finger scrolls it (tablet, phone).
