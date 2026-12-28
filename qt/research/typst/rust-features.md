# With Rust in the build: features worth it, and how it stays removable (research, 2026-12)

Goes with [the Typst research](README.md). The author's shortlist of what else Rust could bring (2026-12-27): **`.bib`
support with the references as a table, Loro, iroh, Harper, ocrs**. The author's question with it: which architecture keeps
Rust so decoupled that all of it can be thrown out and the app still works. **Nothing here is built, and only what
is marked so is decided**; the designs are the agent's proposals. None of the five libraries was tried in the app.

## The libraries

Counted 2026-12-27 on crates.io's versions, with their default features, for Linux x86_64. "New" are the crates that
[the Typst probe](probe/) does not have already (by name).

| Library | For | Version, licence | Crates | New |
| --- | --- | --- | --- | --- |
| [hayagriva](https://github.com/typst/hayagriva) | `.bib`, citation styles | 0.10.1, MIT or Apache-2.0 | 80 | **0** (part of Typst) |
| [ocrs](https://github.com/robertknight/ocrs) | text in scans and photos | 0.14.0, MIT or Apache-2.0 | 29 | 14 |
| [Loro](https://github.com/loro-dev/loro) | merging edits | 1.21.3, MIT | 92 | 50 |
| [Harper](https://github.com/Automattic/harper) (`harper-core`) | grammar | 3.2.0, Apache-2.0 | 202 | 98 |
| [iroh](https://github.com/n0-computer/iroh) | device to device | 1.7.0, MIT or Apache-2.0 | 233 | 154 |

- iroh (`ring`) and Harper (`zstd-sys`) compile C code as they are set by default; Typst has only a little assembly.
- To check for each: the size it adds, whether it builds for all five platforms, its memory.

## Keeping it removable

The pattern is the one of the handwriting search (`qt/src/hwr`): `Recognizer` is the interface, `OrtRuntime` loads ONNX
Runtime when it is first needed, `FakeRecognizer` stands in for it in tests.

```
QML / app
   |
C++ interface       per feature: Typesetter, Bibliography, GrammarChecker, ...
   |
C++ adapter         loads the library when first needed; says why when it is not there
   |  a small C API: UTF-8 text and bytes in, bytes and errors out
xqt-rust            one shared library with every Rust feature, each a cargo feature
```

1. **Only plain data crosses the border**: text, bytes, numbers. No Qt types, no document objects; so no CXX-Qt.
2. **Rust does not touch the document or files.** C++ hands the data in and applies the result, through undo as any
   change. iroh is the exception for the network: behind an interface of its own, and only with the web opt-in.
3. **Rust frees what it allocated**, and catches its panics. Running out of memory or of stack still ends the app.
4. **The C API has a version**: a library of another version is refused.
5. **One library, not one per feature**: they share crates and Rust's runtime.
6. **The CI builds and tests the app without the library too**, else the separation wears off.
7. iOS: bundled as a framework or linked statically, with the same C API (to check).

**Data matters more than code**: nothing a user makes may be readable only through Rust.

| Feature | Without the library |
| --- | --- |
| Typst | the `.typ` is editable text, the last PDF made is kept and shown |
| `.bib` | the file stays as it is; citations keep their last formatted text |
| Harper, ocrs | the feature is gone; text already recognised stays |
| Loro | the `.xopp` or PDF is the document; the sync history is extra data that can be thrown away |
| iroh | no direct sync; documents are not concerned |

The test for each feature: delete the library, start the app, open every document. All opens; what is missing is
disabled and says why.

## 1. `.bib` and the references table

The first one to build: no new crates beside Typst, open in [TODO.md](../../../TODO.md) ("Citations: … `.bib` files"),
and useful in Markdown without Typst. Today's citations feature ([citations.md](../../docs/features/citations.md))
finds papers by title, reads arXiv IDs and downloads from arXiv; it has no list of references.

**The table** (a sketch):
- One row per entry: title, authors, year, where published, type, citation key, tags or keywords; columns chosen,
  sorted and sized; a search field over all; filters by type, year, "has a PDF", "cited here".
- **The paper in the library**: each entry linked to its PDF, found with what exists (`LibraryIndex::findTitle`, the
  arXiv ID in the file name). A tap opens it, or beside the notes; without one: Find paper / arXiv, as today.
- **Edit** an entry in a form beside the table (fields by type); add one by hand, from an arXiv ID (title, authors and
  year come from its API already), or by pasting BibTeX. Warnings: key used twice, missing fields, same paper twice.
- **Cite**: insert `[@key]` into Markdown (Pandoc's way) or `@key` into Typst, from the table or while typing `@`; the
  list of references written at the end in a chosen style.
- On a phone: a list of cards and the form as a sheet, not a table.

**What to mind**:
- **Never rewrite the user's `.bib` as a whole.** It is often shared with LaTeX or exported by Zotero. Parsing and
  writing it again can lose comments, macros, order and spacing: only the text of the changed entry is replaced.
- hayagriva has its own model of an entry. Which `.bib` fields it drops is to check; the table shows fields from the
  file itself, hayagriva formats.
- A file another program keeps (Zotero's export) is opened read-only by choice: changes there would be overwritten.
- `[@key]` in our Markdown: other apps show it as text; Pandoc understands it.

Without Rust the table still works if the reading of `.bib` is C++; only the formatting by styles needs hayagriva.
Worth deciding first: a small `.bib` reader of our own (C++), needed anyway for replacing one entry's text.

**Which `.bib` (decided by the author, 2026-12-27): both**, one for the library and one of a document's own. How, as
proposed:
- The library's `.bib` is the default; a document can name its own, as LaTeX users expect.
- To settle: where a document names its file (front matter `bibliography:` in a `.md`, as Pandoc reads it;
  `#bibliography("…")` in a `.typ`; a `.xopp` has no place for it yet), and whether a key that its own file lacks is
  then looked up in the library's (and which wins when both have it: the document's own).
- The table says which file it shows, and copies an entry from one to the other.

**Decide**: which styles come with the app?

## 2. Loro: merging and collaboration

[collaboration.md](../collaboration.md) has the design: the sync layer lies beside the document, ink needs only a small
CRDT of our own, a library is wanted for **text** (Markdown, `.typ`), Loro first to evaluate.
- Useful before any live session: merging a text changed on two devices.
- To check: whether Loro should then carry ink and pages too (one mechanism instead of two); its memory with a page of
  thousands of strokes; its file format's stability between versions.
- Needs stable IDs on elements first (`xqt-id`, not built).

## 3. iroh: from device to device

Laptop and tablet find each other by key and send documents or changes directly, encrypted, without a cloud folder.
- The first use could be plain: "send this document to my tablet", pairing by a QR code. It needs no merging.
- When no direct connection is possible, encrypted data goes through a relay. The default relays are run by iroh's
  makers: a choice for the author (theirs, one's own, or the local network only).
- Android and iOS stop background networking (collaboration.md, "Mobile"): both apps open while they sync.
- The heaviest of the five, and the only one that is a network service. The research had libdatachannel (C++) ahead of
  it unless Rust is in the build anyway: with Rust this is open again.

## 4. Harper: grammar and spelling offline

Marks in Markdown (later `.typ`, text boxes), a tap shows the suggestions; nothing leaves the device.
- **English only** (its README, 2026-12-27; other languages are welcome as contributions). Many users here write German,
  so it must recognise the language or be set per document, and stay off elsewhere.
- Names and terms: a personal dictionary, kept with the app's settings.
- Math, code, links and Markdown's marks are left out of what is checked (our parser knows them; Harper has a Markdown
  parser of its own: to check which is better).
- Runs on a worker after a pause in typing, only on the changed paragraphs.

## 5. ocrs: text in scans and photos

Makes scanned PDFs and photographed pages searchable, with a text layer in PDFs. TODO.md has OCR as undecided, with
Tesseract, and "never automatic".
- **Latin alphabet only**, English above all (its README). Whether it reads ä, ö, ü and ß is **the first thing to
  check**: if not, it is out for German scans.
- Its models are separate files that its command-line tool downloads: ours would come with the app or on request, as the
  handwriting models do. Their licence is to check.
- It runs its models with its own engine (RTen), beside ONNX Runtime that we ship: compare with an OCR model in ONNX
  Runtime, which needs no Rust, and with Tesseract, on the same German and English scans.
- Printed text only; handwriting stays with our own recogniser.

## Order

| | Why there |
| --- | --- |
| 1. `.bib` and the table | no new crates, clear use, independent of the rest |
| 2. Loro for texts | with "merge changed files"; needs `xqt-id` for more than text |
| 3. iroh | when merging works; sending one document can come earlier |
| 4. Harper | small in the UI, but English only |
| 5. ocrs | after the comparison with ONNX Runtime and Tesseract |

Typst itself comes first or beside 1: it brings the wrapper library that all of them use.
