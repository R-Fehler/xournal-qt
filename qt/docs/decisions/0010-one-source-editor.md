# ADR-0010: One editor for source, our own, on Qt Quick's text field

- Status: **Accepted** (the author's decision of 2026-12-29). Built in the block `qt/source-editor` ([TODO.md](../../../TODO.md)).

## Context
Source was edited in three ways, each with its own keys, undo and look: Typst in a `TextArea` beside its pages, the
Markdown of a page in another `TextArea`, and a `.md`'s source, `.txt` and code files typed on A4 pages. Whatever a
writer expects of an editor (text size, moving lines, changeable keys) had to be made up to three times, and was not. The
focus is prose: Markdown, plain text, Typst, and the code blocks in them. People who come from Overleaf, VS Code or
Neovim should feel at home.

## Decision
- **One `SourceEditor`** (QML, on `TextArea` and its `QTextDocument`) for every text shown as its source. Formatted
  Markdown and text boxes written on the page are not source and keep `MarkdownEditor` and `TextEditor`.
- **What differs between languages is behind `SourceLanguage`** (`qt/src/editor`, Qt Gui, no Quick): indenting, comment
  marks, pairs, lists, commands, colours, outline. In a code block, that block's language answers.
- **Every command has a name.** Keys, buttons and menus call it by that name; which keys it has is the user's
  (`ShortcutsModel`, a scope of its own beside the window's).
- **What knows more than the text** (Typst's suggestions and descriptions, Markdown's labels) is asked asynchronously and
  is optional.

## What it costs
Folding and several cursors would be our own work: `TextArea` has neither. If they are needed, or a very long text is too
slow in it, the text field can be exchanged below these interfaces.

## Considered
- **qutepart-cpp** (MIT, Qt 6.8, several cursors, folding, minimap): a `QPlainTextEdit`, so a widget. In a Qt Quick window
  ([ADR 0001](0001-ui-host.md)) it would be a foreign surface: popups over it, touch, the on-screen keyboard, Android. Its
  strengths are for code, and its colours are Kate's, which KSyntaxHighlighting gives us already.
- **QMLCodeEditor** (blquinn; Qt Quick, folding, several cursors, Vim keys): the right kind, but on 2026-12-28 it had no
  licence, one author, version 0.1, and neither completion, accessibility nor Typst. Worth another look later.
- **KTextEditor, Scintilla**: widgets too. **Monaco, CodeMirror**: a web engine for a text field.
