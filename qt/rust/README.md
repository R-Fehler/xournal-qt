# The app's Rust library

What the app takes from Rust, as one shared library with a small C API: today [Typst](https://typst.app) 0.15.1, for
[Typst documents](../docs/features/typst.md). Why it is built this way: [ADR 0009](../docs/decisions/0009-rust-library.md).

The app is built, runs and passes its tests without it. It is opened at run time (`qt/src/typst/TypstLibrary.h`).

## Building it
```sh
qt/scripts/rust-build.sh                  # → build-qt/libxqt_rust.so, next to the app: it finds it there
qt/scripts/rust-build.sh --build-dir <dir>
cmake --build build-qt --target xqt-rust  # the same, from CMake
qt/scripts/rust-build.sh --test           # the crate's tests
```
On Windows run it in Git Bash or MSYS2, with Visual Studio's C++ tools (→ `xqt_rust.dll`); on macOS it makes
`libxqt_rust.dylib`. `--target aarch64-linux-android` is for the APK (`android-build.sh` calls it when cargo is there),
`--target aarch64-apple-ios` for a static library for iOS ([ios.md](../docs/development/ios.md)).

It needs cargo (Rust 1.92 or newer, [rustup](https://rustup.rs)) and the internet the first time (crates.io, exactly
the versions of `Cargo.lock`). The first build takes about six minutes on four cores. cargo's files are in the build
folder (`rust-target`, `rust-test`), which git ignores. **The built library is never committed.**

The app looks for `libxqt_rust.so` in this order: the file named by `XQT_RUST_LIBRARY` (then nowhere else; `/none`
starts the app without it), on macOS the bundle's `Frameworks`, `<app>/../lib/xournal-qt/` (the Linux packages), next to
the program (Windows, a build folder), and by its name where the system looks (Android). `xournal-qt` started from the build folder needs nothing set.

## Parts
| File | Job |
| --- | --- |
| `include/xqt_rust.h` | the C API: the only thing of this folder that the app's build uses |
| `src/ffi.rs` | the C API's side in Rust: checks what comes in, catches panics |
| `src/engine.rs` | compiling a text: the folder it may read, fonts, limits, errors with their places, PDF |
| `src/places.rs` | from a point of a page to the source and back |
| `src/ide.rs` | writing help: suggestions, descriptions, definitions (Typst's `typst-ide`) |
| `src/guard.rs` | what stops a document without an end, or one that wants all the memory |
| `tests/documents.rs` | documents through the Rust side; `tests/c_api.rs`: through the C API |
| `tests/documents/` | a report with a bit of everything (the UI tests open it too) |

## Changing it
- **A change of the C API** that an app built before could not live with: `XQT_RUST_ABI_VERSION` in the header and
  `ABI_VERSION` in `src/lib.rs` go up together. The app refuses a library with another number.
- **A new Typst version**: change the `=0.15.1` of the four crates in `Cargo.toml`, `cargo update -p typst`, run the
  tests. Its Rust API changes with every version; a document can look different.
- **More from Rust** (rust-features.md in [research/typst](../research/typst/rust-features.md)): a cargo feature, a
  block of functions in the header, an adapter in the C++ module that uses it.

## Licences
Typst is Apache-2.0, its fonts and the crates' licences are listed in [packaging/copyright](../packaging/copyright).
Apache-2.0 fits version 3 of the GPL, not version 2: the app with this library is distributed under version 3 (the
app's sources say "2 or later").
