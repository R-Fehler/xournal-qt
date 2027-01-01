# Building

The fork's build root is `qt/CMakeLists.txt`, not the repository's root (that is upstream's GTK build, which the fork
leaves untouched and does not use).

## On a Linux machine

```sh
qt/scripts/linux-deps.sh                                   # Debian, Ubuntu: the packages the build needs
cmake -S qt -B build-qt -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DXQT_FAST_DEV=ON
cmake --build build-qt -j$(nproc) --target <what you need>  # e.g. xournal-qt, xqt-canvas-tests
./build-qt/xournal-qt
```

- **Qt**: `find_package(Qt6 6.5)` is declared, but the CI and the releases build with Qt 6.8 (Debian 13), 6.10
  (Ubuntu 26.04) and 6.11 (Ubuntu 22.04 with Qt from qt.io, the AppImage). **Use no Qt API newer than 6.8** in C++ or
  QML, and no QML property named like a JS global (`console`, …). Ubuntu 24.04's own Qt (6.4) and Ubuntu 22.04's
  (6.2) are too old: there `XQT_QT_DOWNLOAD=1 qt/scripts/linux-deps.sh` installs the rest without Qt, then
  `qt/scripts/linux-qt.sh /opt/qt` downloads Qt from qt.io (aqtinstall) and a newer CMake (22.04's 3.22 is too old
  for KDE's CMake files) and builds KSyntaxHighlighting against that Qt; put `/opt/qt/tools/bin` first on `PATH` and
  configure with `-DCMAKE_PREFIX_PATH=/opt/qt/<version>/gcc_64`.
- **qpdf** is built with the app (`qt/cmake/XqtQpdf.cmake` downloads its pinned source when the build is configured);
  `-DXQT_SYSTEM_QPDF=ON` takes the system's (12 or newer).
- **libqalculate** for the calculator is built with the app too (`qt/cmake/XqtQalculate.cmake`, a pinned download); it needs
  `libgmp-dev` and `libmpfr-dev`. Without them the app has no calculator.
- **libgit2** for [git in the library](../features/git.md) is built with the app, too (`qt/cmake/XqtLibgit2.cmake`, a pinned download;
  `-DXQT_LIBGIT2_SOURCE_DIR=<unpacked libgit2-1.9.8>` for offline builds). `-DXQT_GIT=OFF` leaves it out. Its logins are kept in the system's keychain (QtKeychain, vendored); on Linux the headers of libsecret
  (`libsecret-1-dev`) are needed for GNOME's and others', without them only KWallet is used.
- **`XQT_FAST_DEV=ON`** is for development builds only (CI and releases leave it off): QML is not compiled ahead of
  time (an edit of a QML file rebuilds in seconds instead of minutes), debug info is line tables only (`-g1`), and lld
  links when installed. A build folder is about 1.2 GB.
- Other options (`qt/CMakeLists.txt`, `qt/cmake/*.cmake`): `XQT_BUILD_TESTS`, `XQT_BUILD_CLI` (on on the desktop),
  `XQT_AUDIO` / `XQT_REQUIRE_AUDIO` (Qt Multimedia for recordings), `XQT_HWR_ONNX` (handwriting search),
  `XQT_BUILD_SPIKES` (off: the input spike of ADR 0001 in `qt/spikes/`).
- **ccache** is used when installed (`XQT_USE_CCACHE`), with the workspace as its base directory, so a new worktree
  reuses the objects the other checkouts compiled. It needs ccache 4.7 or newer.
- **Typst** ([features/typst.md](../features/typst.md)) needs a library in Rust that the app loads at run time. The build
  and the tests do not need it; without it the app says that Typst is not available. `qt/scripts/rust-build.sh` (or
  `cmake --build build-qt --target xqt-rust`) builds it into the build folder, where the app finds it: Rust 1.92 or newer
  (rustup) and six minutes the first time ([qt/rust/README.md](../../rust/README.md)). Not beside a full build of the app.
- Build only the targets you need; the test binaries and their labels are in [testing/README.md](../testing/README.md).

### A big machine

A build of everything without a compiler cache takes about a quarter of an hour on the CI's runners and scales with
the cores. On a machine with many cores and plenty of memory: `-j$(nproc)` for the build, and the full suite locally (`ctest --test-dir build-qt
-j$(nproc)`; about 1900 tests, the `ui` label is most of the time). Several worktrees can build side by side (each build
folder about 1.2 GB with FAST_DEV); ccache shares their objects.

### A small machine shared by several builds

On a 4- or 8-thread machine, run at most two or three builds at a time, and with several agents at once run every
build and test through `qt/scripts/build-slot.sh` (two slots, each capped at 3 CPUs and 4 GB, low priority) with
`-j3`: five unlimited builds once ran a 16 GB machine out of memory.

```sh
qt/scripts/build-slot.sh cmake --build build-qt -j3 --target xqt-ui-tests
```

Leave the full suite to GitHub there ([ci.md](ci.md), "Block tests").

## In a Claude Code cloud container

The container (Ubuntu 24.04) has only Qt 6.4 and cannot download from GitHub. `qt/scripts/cloud-env.sh` sets up Qt and
the libraries from conda-forge (several GB the first time; seconds when it is there):

| Environment | Qt | Use | Build folder |
| --- | --- | --- | --- |
| `/opt/xqt-env` | 6.9 | the default | `build-qt` in the worktree |
| `/opt/xqt-env68` | 6.8 | UI tests of popups, keys and window states (Qt 6.7 and 6.8 differ: e.g. a closing popup still takes keys) | a second build folder (`build-qt68`) |

```sh
source /opt/xqt-env/cloud-env.env                         # in every shell that builds or tests
cmake -S qt -B build-qt $XQT_CMAKE_ARGS -DXQT_FAST_DEV=ON
```

Use the `ctest` of the CMake that configured the build (the one the environment puts on `PATH`): the tests are listed
when ctest runs (`PRE_TEST` discovery), and a `ctest` of another CMake version aborts on every label.

## The CI's containers on a desktop

`qt/scripts/ci-container.sh` builds and tests in the CI's containers (Debian 13 with Qt 6.8, or Ubuntu 22.04 with Qt
6.11 from qt.io), to reproduce a failure that shows only on GitHub: [ci.md](ci.md).

## Other platforms

[android.md](android.md), [windows.md](windows.md), [macos.md](macos.md). Their workflows run when a release is cut or
when started by hand ([ci.md](ci.md)); [releasing.md](releasing.md) has the packages.

## Vendored code

`qt/3rdparty/` holds vendored libraries (md4c, MicroTeX, xdiff, QtKeychain, libogg, libvorbis, ONNX Runtime's headers, a part of Boost.Math, some of D3, gemoji); each has
a `README.xournal-qt.md` with its version and what was changed. A global gitignore on some machines ignores common
folder names (`lib/`, `env/`, `build/`, `out/`, `dist/`): after adding code there, check
`git status --ignored qt/3rdparty` and add what is missing with `git add -f` (plus a `.gitignore` there with
`!name/`). A build in the worktree works with the files uncommitted; a clean checkout does not.
