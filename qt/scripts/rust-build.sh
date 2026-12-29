#!/usr/bin/env bash
# Build the app's Rust library (qt/rust: Typst) and put it next to the app of a build folder, which finds it there:
#   qt/scripts/rust-build.sh [--build-dir <dir>] [--target <Rust target>] [--test]
# --build-dir: the app's build folder (default: build-qt in the repository). cargo's own files go into its rust-target.
# --target: for another system than this one (its standard library is fetched with rustup):
#     aarch64-linux-android                       the APK (qt/scripts/android-build.sh); needs ANDROID_NDK_ROOT
#     aarch64-apple-ios, x86_64-apple-ios, aarch64-apple-ios-sim
#                                                 iPad and iPhone, and the simulator (Intel, Apple Silicon): a static
#                                                 library, only on a Mac
# --test: run the crate's tests instead of building the library.
# Linux, macOS and Windows (Git Bash or MSYS2, with Visual Studio's C++ tools: the DLL needs no other DLL than Windows').
# Needs cargo (Rust 1.92 or newer). The first build takes some minutes and fetches the crates from crates.io, the
# versions of Cargo.lock only. The app is built without it, and looks for the library when Typst is asked for
# (qt/docs/features/typst.md, qt/rust/README.md).
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
build="$root/build-qt"
target=""
test=no
while [ $# -gt 0 ]; do
    case "$1" in
        --build-dir) build="$2"; shift 2 ;;
        --target) target="$2"; shift 2 ;;
        --test) test=yes; shift ;;
        *) sed -n '2,15p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 2 ;;
    esac
done
command -v cargo >/dev/null || PATH="$HOME/.cargo/bin:$PATH"
if ! command -v cargo >/dev/null; then
    echo "cargo was not found: install Rust (https://rustup.rs, or the distribution's rustup) first" >&2
    exit 1
fi
mkdir -p "$build"
build="$(cd "$build" && pwd)"
native() { if command -v cygpath >/dev/null; then cygpath -m "$1"; else echo "$1"; fi; }  # (a path as cargo takes it)

library=libxqt_rust.so
crate_type=cdylib
case "$(uname -s)" in
    MINGW* | MSYS* | CYGWIN*)
        # Visual C++'s target with its runtime inside: the C API passes nothing that would have to be freed by the
        # runtime of the other side, so it goes with an app that MinGW built
        library=xqt_rust.dll
        target="${target:-x86_64-pc-windows-msvc}"
        export CARGO_TARGET_X86_64_PC_WINDOWS_MSVC_RUSTFLAGS="-C target-feature=+crt-static"
        ;;
    Darwin)
        library=libxqt_rust.dylib
        ;;
esac
case "$target" in
    aarch64-linux-android)
        library=libxqt_rust.so
        : "${ANDROID_NDK_ROOT:?the Android NDK is needed (qt/docs/development/android.md)}"
        tools="$(echo "$ANDROID_NDK_ROOT"/toolchains/llvm/prebuilt/*/bin)"
        # (28: the oldest Android of the app, qt/cmake/XqtAndroid.cmake)
        export CARGO_TARGET_AARCH64_LINUX_ANDROID_LINKER="$tools/aarch64-linux-android28-clang"
        export CC_aarch64_linux_android="$tools/aarch64-linux-android28-clang"
        export AR_aarch64_linux_android="$tools/llvm-ar"
        # (memory pages of 16 KB, as Android 15 has on some devices)
        export CARGO_TARGET_AARCH64_LINUX_ANDROID_RUSTFLAGS="-C link-arg=-Wl,-z,max-page-size=16384"
        ;;
    *-apple-ios | *-apple-ios-sim)
        library=libxqt_rust.a
        crate_type=staticlib
        ;;
esac

cd "$root/qt/rust"
target_args=()
if [ -n "$target" ]; then
    target_args=(--target "$target")
    if command -v rustup >/dev/null; then
        rustup target add "$target"
    fi
fi
if [ "$test" = yes ]; then
    # (optimised as the library is, but linked fast: each test file is a program of its own)
    CARGO_PROFILE_RELEASE_LTO=off CARGO_TARGET_DIR="$(native "$build/rust-test")" \
        exec cargo test --release --locked ${target_args[@]+"${target_args[@]}"}
fi
CARGO_TARGET_DIR="$(native "$build/rust-target")" \
    cargo rustc --release --locked --lib --crate-type "$crate_type" ${target_args[@]+"${target_args[@]}"}
built="$build/rust-target/${target:+$target/}release/$library"
# (a new file in the old one's place: a running app keeps the one it has open)
cp "$built" "$build/$library.new"
mv -f "$build/$library.new" "$build/$library"
echo "Built $build/$library ($(du -h "$build/$library" | cut -f1))"
