# ADR-0009: What the app takes from Rust is one shared library, loaded at run time behind C++ interfaces

- Status: **Accepted** for Typst on Linux (the author's decision of 2026-12-27: Typst comes in, and Rust with it).
  The research behind it: [research/typst](../../research/typst/README.md) and
  [rust-features.md](../../research/typst/rust-features.md). What it is used for:
  [features/typst.md](../features/typst.md). How it is built: [qt/rust/README.md](../../rust/README.md).
- 2026-12-29: on **Windows, macOS and Android** too, and in every package
  ([releasing.md](../development/releasing.md#typst-the-rust-library)).

## Context
Typst is a Rust library of about 290 crates. The app is built with CMake for five platforms, by contributors and by a
CI that have no Rust. Typst is before 1.0 and changes its Rust API with every version. The author wants it to stay
removable, and more may come from Rust later (`.bib` files, Loro, Harper, ocrs).

## Decision
- **One crate, `qt/rust`** (`xqt-rust`), is the only Rust in the repository: one shared library for all that comes from
  Rust, a cargo feature for each part, `Cargo.lock` committed, Typst pinned exactly. One library, as each would carry
  Rust's standard library and shared crates again.
- **A small C API** ([xqt_rust.h](../../rust/include/xqt_rust.h)): plain structs, UTF-8, handles; what the library
  allocates, it frees; panics are caught at it; a version number that the app compares before it calls anything else.
- **Opened at run time** (`TypstLibrary`), as ONNX Runtime is: the build of the app needs neither Rust nor the library,
  only the C header. Missing, or of another version of the API: the feature says so, everything else works.
- **The app knows a C++ interface**, not the C API: `Typesetter` (`qt/src/typst/Typesetter.h`). Its one adapter
  (`RustTypesetter`) includes the header. Tests give the app a typesetter of their own, so everything but the adapter is
  tested without Rust.
- **What Rust is given to do cannot take the app down or hold it up.** The compiler works on threads of its own. Nobody
  waits for it longer than allowed: work without an end is abandoned with its threads, at the lowest priority. The
  library's allocator counts what an engine takes and stops it at its limit (`src/guard.rs`).
- **The network stays in the app.** Typst packages (2026-12) are downloaded by the app (Qt Network, after the user agreed
  to the list); the library only reads Typst's package folders and unpacks an archive it is handed into the folder of
  downloaded packages (`xqt_typst_install_package`, version 2 of the API). No HTTP or TLS crate is in it.
- **Built by a script or a CMake target** (`qt/scripts/rust-build.sh`, target `xqt-rust`, not a part of `all`), put
  next to the app of the build folder. Never committed.

## Removing it
Delete `qt/rust/`, `qt/src/typst/`, `qt/cmake/XqtTypst.cmake`, `src/app/TypstControl.*`, `TypstDocument.*`,
`qml/Typst*.qml`, `session/TypesetPages.cpp` and what names them. A `.typ` is then a text file to read.
No file of the user's holds anything of it.

## What it costs
- 50 MB of library (15 MB compressed), about six minutes for a first build, crates to keep up to date.
- A C API written by hand, and its functions looked up by name.
- An abandoned compilation keeps its memory and a thread until it ends or the app does. (An engine that went over its
  memory limit sleeps for good and keeps up to that limit.)

## Considered
- **A helper program** (or the `typst` program itself) instead of a library: it can be killed, with all its memory, and
  a stack overflow in it would not end the app. Against it: iOS allows none, Android hardly, and the places for both
  ways between text and pages would have to be carried over. The `Typesetter` interface would allow it later.
- **Linked at build time** (Corrosion, cxx): the build of the app would need Rust everywhere.
- **A library per feature**: several copies of Rust's standard library and of shared crates.
