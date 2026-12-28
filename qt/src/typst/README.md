# typst: Typst text into pages

Target `xqt-typst` (`qt/cmake/XqtTypst.cmake`). What the app needs of Typst, without the app: the compiler behind an
interface, the worker, and the source's colours and keys. The files in the window are `src/app/TypstDocument`,
`TypstControl`; the document is a `DocumentSession` (`session/TypesetPages.cpp`).

| Class | Job |
| --- | --- |
| `Typesetter`, `Typeset` | what a compiler is to the app: a text in, pages, errors and their places out; from a place of the pages to the source and back |
| `TypstLibrary` | the Rust library opened at run time (`qt/rust`), looked for where the build and a package put it |
| `RustTypesetter` | the adapter to its C API (`qt/rust/include/xqt_rust.h`), the only one that includes it; UTF-8 to UTF-16 |
| `TypesetQueue` | the one worker of a window: the newest text of each document, limits, giving up |
| `TypstTokens`, `TypstHighlighter` | the source's colours, line by line; the errors' and warnings' marks |
| `SourceEdit` | the keys of an editor for source: indent, a new line's indent and list mark, comment, surround |

**May depend on**: `xoj-util` (paths) and Qt Gui. Not on the session, the canvas or the app.

**Threads**: `TypesetQueue` has one of its own; the library's threads are its own and are abandoned when their work
does not end ([ADR 0009](../../docs/decisions/0009-rust-library.md)).

**Tests**: `qt/tests/typst` (label `typst`). Those that need the library skip without it; the others use
`qt/tests/support/FakeTypesetter.h`. **Docs**: [Typst documents](../../docs/features/typst.md).
