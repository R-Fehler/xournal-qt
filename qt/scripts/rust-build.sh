#!/usr/bin/env bash
# Build the app's Rust library (qt/rust: Typst) and put it next to the app of a build folder, which finds it there:
#   qt/scripts/rust-build.sh [--build-dir <dir>] [--test]
# --build-dir: the app's build folder (default: build-qt in the repository). cargo's own files go into its rust-target.
# --test: run the crate's tests instead of building the library.
# Needs cargo (Rust 1.92 or newer). The first build takes some minutes and fetches the crates from crates.io, the
# versions of Cargo.lock only. The app is built without it, and looks for the library when Typst is asked for
# (qt/docs/features/typst.md, qt/rust/README.md).
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
build="$root/build-qt"
test=no
while [ $# -gt 0 ]; do
    case "$1" in
        --build-dir) build="$2"; shift 2 ;;
        --test) test=yes; shift ;;
        *) sed -n '2,9p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 2 ;;
    esac
done
command -v cargo >/dev/null || PATH="$HOME/.cargo/bin:$PATH"
if ! command -v cargo >/dev/null; then
    echo "cargo was not found: install Rust (https://rustup.rs, or the distribution's rustup) first" >&2
    exit 1
fi
mkdir -p "$build"
build="$(cd "$build" && pwd)"
cd "$root/qt/rust"
if [ "$test" = yes ]; then
    # (optimised as the library is, but linked fast: each test file is a program of its own)
    CARGO_PROFILE_RELEASE_LTO=off CARGO_TARGET_DIR="$build/rust-test" exec cargo test --release --locked
fi
CARGO_TARGET_DIR="$build/rust-target" cargo build --release --locked
# (a new file in the old one's place: a running app keeps the one it has open)
cp "$build/rust-target/release/libxqt_rust.so" "$build/libxqt_rust.so.new"
mv "$build/libxqt_rust.so.new" "$build/libxqt_rust.so"
echo "Built $build/libxqt_rust.so ($(du -h "$build/libxqt_rust.so" | cut -f1))"
