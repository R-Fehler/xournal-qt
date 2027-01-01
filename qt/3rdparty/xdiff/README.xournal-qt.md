# xdiff (vendored)

Finds the lines in which two texts differ, for the changes shown in the source editor (`qt/src/editor/TextDiff.*`,
[text-changes.md](../../docs/features/text-changes.md)). It is the library git uses: small, fast on long texts, and its
heuristics give the changes the edges a reader expects.

- Upstream: git's fork of LibXDiff, in the form libgit2 carries it: https://github.com/libgit2/libgit2, `deps/xdiff`.
- Version: libgit2 2.0.0, taken from the crate `libgit2-sys` 0.19.0+2.0.0 (crates.io).
- Files: all of `deps/xdiff` but `xmerge.c` (merging, not used) and `CMakeLists.txt`, copied unchanged. `git-xdiff.h` is
  ours: it stands for what git or libgit2 give xdiff (memory, a few macros), and gives its functions names of their own.
- License: LGPL 2.1 or later (`COPYING.LIB`); `xhistogram.c` is under the Eclipse Distribution License 1.0 (BSD,
  3 clauses), which it says itself.
