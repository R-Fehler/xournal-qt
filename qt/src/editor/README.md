# editor: the source editor without a window

Target `xqt-editor` (`qt/cmake/XqtEditor.cmake`). One editor for all source ([ADR 0010](../../docs/decisions/0010-one-source-editor.md)):
Typst, Markdown source, plain text, code. Here is what it does to a text; the editor on the screen is
`src/app/qml/SourceEditor.qml`, with a `SourceDocument` (`src/app`) for each open file.

| Class | Job |
| --- | --- |
| `SourceLanguage` | what a command (by its name: "indent", "strong") does in a language, and its colours; itself plain text |
| `SourceEdit` | the changes the languages are made of, each one undo step |
| `SourceHighlighter` | colours line by line (a subclass per language), and marks of errors that move with their text |
| `TextDiff` | in what two texts differ: lines, words, which lines stand beside each other ([text-changes.md](../../docs/features/text-changes.md)) |

**May depend on**: Qt Gui. Not on Qt Quick, the session or the app. A language that needs more lives in the module that has
it (`typst/TypstLanguage`).

**Tests**: `qt/tests/editor` (label `editor`).
