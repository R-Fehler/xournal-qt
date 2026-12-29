# The source editor

One editor for every text that is shown as its source ([ADR 0010](../decisions/0010-one-source-editor.md)). It is made for
prose with markup and the code blocks in it. **Used by**: Typst files ([typst.md](typst.md)). Formatted Markdown and text
boxes written on the page are not source: [markdown-boxes.md](markdown-boxes.md).

## The text
- Colours by language, line numbers (a tap puts the cursor on the line; errors are marked there), the line of the cursor
  tinted, long lines wrapped.
- **Text size**: Ctrl + `+` / `-` while the keys are in the text (on the pages they zoom the pages), Ctrl + the wheel, or two
  fingers; Ctrl+0 is the usual size again. The line at the top stays in view. It is one size for all texts, and kept.

## Settings → Source editor
Applied at once in every open editor: font (the system's monospaced, sans serif or serif one, or an installed monospaced
font), size, line numbers, wrapping (off: the text scrolls sideways), a longest line (in letters; the text then stands in the
middle of a wide window), the spaces of an indentation, suggestions while typing (off: only with their key).

## Code
`qt/src/app/qml/SourceEditor.qml` (the editor), `SettingsEditor.qml`; `qt/src/app/SourceDocument.*` (its text and the document's
kept together, undo, commands, find); `qt/src/editor` (languages, changes of a text, marks); `qt/src/shell/EditorSettings.*`
(`app.editor`). A kind of file adds what it has of its own from outside, as `TypstEditor.qml` does. Tests: `-L editor`,
`SourceEditorTest.*` (`-L ui`; `XQT_EDITOR_SHOTS=<folder>` for pictures).

## On the device
- [ ] Two fingers on the text change its size, one finger scrolls it (tablet, phone).
