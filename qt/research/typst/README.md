# Typst in xournal-qt (research, 2026-12)

Research for the author's question (2026-12-25): what it takes to ship the [Typst](https://typst.app) compiler with the
app, so that Typst source is written on the left and its PDF is seen on the right. **Decided and built since** (a first
version on Linux, 2026-12-28): [features/typst.md](../../docs/features/typst.md) says how it works,
[ADR 0009](../../docs/decisions/0009-rust-library.md) how the library is built in, and `qt/rust` has the code that the probe
here was the start of. What is below is the research as it was; its recommendations are the agent's.

- **Measured** means run in the cloud container (Linux x86_64, 4 cores) with Typst 0.15.1, 2026-12-25 and 27.
- **To check** marks what was not tried or only known from memory.

What else Rust could bring (`.bib` with a references table, Loro, iroh, Harper, ocrs), and how all of it stays removable:
[rust-features.md](rust-features.md).

## In short

| Question | Answer |
| --- | --- |
| Can it be shipped inside the app? | Yes: Typst is a Rust library (Apache-2.0, fits our GPL-3.0-or-later). No external program, no network. |
| What does it add? | A library of 50 MB, **15 MB compressed**, fonts included (measured, Linux) |
| Fast enough to be live? | Yes: about 10 ms for a short text, 0.2 s after an edit in 102 pages (measured) |
| Every platform? | Its code compiles for Linux, Windows, Android, macOS and iOS; it ran only on Linux (below) |
| The lasting cost | Rust in the build of every platform, about 300 crates to keep up to date, an editor for source code |
| Recommendation | A contained prototype on Linux; before it, features that help more users (study mode, merging changed files) |

## Measurements

| | |
| --- | --- |
| The probe library (release, stripped, thin LTO) | 50.3 MB; 14.9 MB with xz |
| The official `typst` program | 56 MB (Linux), 45 MB (macOS arm64), 52 MB (Windows); 14 to 22 MB to download |
| 3 sections, in the library | 27 ms first, 7 ms unchanged, 10 ms after an edit |
| 130 sections (102 pages), in the library | 486 ms first, 92 ms unchanged, 200 ms after an edit |
| Memory of the process | 44 MB with the short text, 207 to 318 MB with the 102 pages |
| Build from nothing | 6 min (release, 3 jobs) |

The test text is made by `measure.py`: headings, filler text, a formula, a reference and a table per section, no
pictures. Real documents with pictures or packages were not measured. Not measured either: any tablet.

## Platforms

| Target | Done | Result |
| --- | --- | --- |
| Linux x86_64 | release build, run | makes PDFs |
| Windows (`x86_64-pc-windows-gnu`) | debug build, linked with Ubuntu's MinGW | a DLL that exports the function; not run |
| Android arm64, macOS arm64, iOS arm64 | `cargo check` | compiles; not linked, not run |

- No dependency needs a C library of its own. One crate (`psm`) has a little assembly and needs a C compiler for the
  target. Without the platform's tools, Clang does (this is how the checks were made; for the others likewise):

  ```sh
  rustup target add aarch64-linux-android
  CRATE_CC_NO_DEFAULTS=1 CC_aarch64_linux_android=clang AR_aarch64_linux_android=llvm-ar \
      CFLAGS_aarch64_linux_android="--target=aarch64-linux-android28 -c" \
      cargo check --locked --target aarch64-linux-android
  ```

- Windows: the test DLL uses the old C runtime (`msvcrt`), our MSYS2 build uses UCRT. Building with MSYS2's own Rust
  avoids mixing them (to check); in any case memory is freed by the side that allocated it.
- Typst 0.15 needs Rust 1.92 or newer; distributions often have an older one, so the CI installs and pins it.
- iOS: an app cannot start a helper process, so a runaway document must be stopped inside the app (to check how). The
  GPL and Apple's App Store are a question for the whole app, not only for this.

## How it could be built in

1. **A wrapper crate** with a few C functions: source in; PDF, errors and warnings with their places out. It keeps its
   fonts and Typst's cache between calls, catches panics, and frees its own memory. **Loaded at run time** like ONNX
   Runtime (`qt/packaging/onnxruntime.env`): the app works without it, and only who changes the wrapper needs Rust.
   The architecture: [rust-features.md](rust-features.md#keeping-it-removable). Into
   CMake: [Corrosion](https://github.com/corrosion-rs/corrosion), or a prebuilt library per platform.
2. **What a document may read** is decided by the wrapper (Typst's `World` trait): files of the document's folder, no
   others. Typst's packages (`@preview/…`) come from the internet: only with the app's web opt-in, or bundled ones.
3. **`.typ` as a document** of the library: search, saving, "changed by another program", as for `.md`.
4. **The source on the left**: a code editor with Typst highlighting, line numbers and the errors at their lines. The
   Markdown panel (`MarkdownPanel.qml`) and the text files' editor are a start, not one yet.
5. **The PDF on the right**: the reference split (`ReferenceSplit.qml`) and the PDF view are a base. New: each new PDF
   swapped in without flicker, the place kept. While the source has an error the last good pages stay.
6. **From a place on the page to the source and back.** Typst has parts for it (`typst-ide`, to check). Build it
   early: the review with the pen depends on it.
7. **Compiling** runs on a background worker (ADR 0005's owners), only the newest text, with a limit for documents that
   do not end.

On a phone the two sides are tabs.

## What it would be good for

- **Papers, reports, worksheets**: numbered headings, figures and formulas, captions, references, footnotes and
  bibliographies (`.bib`) come with Typst. Building them into our Markdown is much work for a weaker result.
- **Mark up, then fix** (the strongest on tablets): the draft is read and marked with the pen, a tap on a mark leads to
  its place in the source. Source and preview side by side exist elsewhere; the pen on the draft hardly does.
- **Sketch to figure**: a drawing of a page as a numbered figure of the document.
- **Handwritten formula to Typst**: later; needs a model we do not have.
- **Without a keyboard**: small edits only (the tapped paragraph's source, a row of keys for `#`, `$`, `_`, `{}`, `[]`).

Against it:
- Ink does not follow the text when it reflows (decided so for Markdown,
  [md-pdf.md](../../docs/features/md-pdf.md)), which hurts more when a draft is revised. An answer: "freeze a draft",
  a PDF of this version to write on, with the source beside it.
- Typst is before 1.0: a new version can break old documents. Pin it, and say which version a document was made with.
- [VISION.md](../../../VISION.md) names Markdown as the text format. Typst would be the second one.

## Typst for people who know Markdown

| | Markdown | Typst |
| --- | --- | --- |
| Heading | `# Title` | `= Title` |
| Bold, italic | `**bold**`, `*italic*` | `*bold*`, `_italic_` |
| Lists | `- item`, `1. item` | `- item`, `+ item` |
| Link | `[text](url)` | `#link("url")[text]` |
| Picture | `![alt](a.png)` | `#image("a.png")` |
| Formula | `$\frac{a}{b}$` | `$a/b$` |

The basics are about as easy. What trips people up (each tried): `# Title` is an error, `**bold**` is not bold (a
warning), LaTeX formulas are errors, `ab` in a formula is one name. An error means no new PDF.

Ideas that follow: the formatting bar for Typst too; **"Continue as Typst"** on a Markdown note (formulas are the hard
part: those that cannot be translated are marked). Markdown stays the format of notes, Typst is for what grows into a
paper.

## Decisions for the author

1. Is Rust in the build acceptable? (Also asked in [collaboration.md](../collaboration.md), for shared Markdown
   editing: one toolchain for both; what else it would bring: [rust-features.md](rust-features.md).)
2. A second text format beside Markdown, or none?
3. When: before or after study mode and merging changed files?

## Picking it up

- `probe/`: the compiler as a shared library with one C function (it returns the PDF's size). `examples/features.typ`:
  the features named above. `measure.py`: checks and times the library.

  ```sh
  cd qt/research/typst
  cargo build --release --locked --manifest-path probe/Cargo.toml   # Rust 1.92+; minutes the first time
  python3 measure.py
  ```

- Next steps, in this order: the wrapper with errors and their places; a window with a plain source editor and the live
  PDF on Linux; page ↔ source; one real document written with it. Then decide. For the other platforms, a CI job that
  builds the wrapper on each and compiles `examples/features.typ`.
