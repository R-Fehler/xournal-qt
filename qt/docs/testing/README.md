# Testing

All tests are GoogleTest binaries (`qt/tests/<label>/`), discovered by ctest when it runs. They run off-screen
(`QT_QPA_PLATFORM=offscreen`) with temporary config, cache and data folders (see each `qt/tests/*/main.cpp`), so they
never touch the user's configuration. **They must never write into `test/files`** (upstream's fixtures) or into the
working directory.

## Binaries and labels

1908 tests (2026-10-07, `ctest -N`):

| Label | Binary | Folder | Tests | Time (serial) | What it covers |
| --- | --- | --- | --- | --- | --- |
| `unit` | `xoj-unit-tests` | `qt/tests/unit` + upstream's `test/unit_tests` | 140 | ~3 s | upstream's unit tests, `PageRaster`, region renders, undo |
| `markdown` | `xqt-markdown-tests` | `qt/tests/markdown` | 141 | ~5 s | the Markdown engine |
| `audio` | `xqt-audio-tests` | `qt/tests/audio` | 21 | | Ogg Vorbis, recorder, player (fake devices) |
| `session` | `xqt-session-tests` | `qt/tests/session` | 285 | ~26 s | `DocumentSession`, the PDF formats, file formats |
| `canvas` | `xqt-canvas-tests` | `qt/tests/canvas` | 302 | ~65 s | views, input replay, editors, tools |
| `hwr` | `xqt-hwr-tests` | `qt/tests/hwr` | 84 | | layout, recognisers (tiny stand-in models in `qt/tests/hwr/data`), search |
| `typst` | `xqt-typst-tests` | `qt/tests/typst` | 32 | ~12 s | the compiler's library and its absence, the worker, Typst's colours and commands in the source editor; 9 need the Rust library |
| `editor` | `xqt-editor-tests` | `qt/tests/editor` | 12 | <1 s | the source editor without a window: changes of a text, languages, marks |
| `git` | `xqt-git-tests` | `qt/tests/git` | 28 | ~10 s | repositories, commits, merges and a server (`server.py`; needs `git` and `python3`), Git LFS |
| `quick` | `xqt-quick-tests` | `qt/tests/quick` | 64 | ~74 s | `DocumentCanvasItem`: rendering, input, fractional scales |
| `shell` | `xqt-shell-tests` | `qt/tests/shell` | 434 | ~62 s | library, tabs, models, settings, CLI |
| `ui` | `xqt-ui-tests` | `qt/tests/ui` | 435 | ~1700 s | the real window (`Main.qml` + `AppController`) driven off-screen |
| `golden` | `run_golden.sh` | `qt/tests/golden` | 2 | | `golden-roundtrip`: the CLI saves and loads again (same structure and picture), runs everywhere; `golden-quick`: CLI output against upstream's (skipped without upstream's binary, `XOJ_UPSTREAM_BIN`) |

A few tests run twice with another environment: `FractionalScaleCanvas.quick@125/@167`, `FractionalScale.ui@150`,
`ReadingPhone.ui@phone`, `TimelinePhone.ui@phone`, `PresenterView.ui@2screens` (off-screen screens from
`qt/tests/ui/offscreen-*.json`) and `DarkPagesCanvas.quick@gl` (OpenGL under Xvfb when it is installed).

```sh
cmake --build build-qt -j8 --target xqt-canvas-tests
ctest --test-dir build-qt -j8 -L canvas
ctest --test-dir build-qt -R 'CanvasReplayTest\.' --output-on-failure
build-qt/xqt-ui-tests --gtest_filter='ToolboxTest.*'          # one binary directly, for a debugger
```

## Tiers

1. **While working**: only the labels, or `-R` filters, of what changed. Build only those test binaries. Don't
   rebuild or retest after edits to docs or QML text alone.
2. **Before a block is merged**: the full suite once, on GitHub (push `qt/<block>`: `xqt-block-tests.yml` runs it in
   four shards, [ci.md](../development/ci.md)) or locally on a big machine (`ctest --test-dir build-qt -j$(nproc)`),
   and the UI tests of popups, keys and window states also on Qt 6.8 (below).
3. **The CI** (`.github/workflows/xqt-build.yml`) builds and runs everything on Debian 13 (Qt 6.8) and Ubuntu 22.04
   with Qt 6.11 from qt.io on every push of `master-qt` and `claude/**`. A test that fails only there: reproduce it in the same
   container with `qt/scripts/ci-container.sh` ([ci.md](../development/ci.md)).
4. **The author** runs the long suites and tests by hand on the devices ([device checklist](device-checklist.md)).

The routine run should stay **under a minute**: long tests go behind a label or an environment variable. The UI label
breaks this today (each test starts its own process and loads the whole UI). The UI tests keep the compiled QML in
`build-qt/ui-tests-qmlcache` (`QML_DISK_CACHE_PATH`), so a process does not compile `Main.qml` and its files again:
with `XQT_FAST_DEV` that halved the time of a short test.

## Writing a test

- **A bug gets a failing test first.** Show that it fails for the stated reason, then fix it.
- Start from the closest existing test of the same layer: a session test needs no view; a canvas test builds a
  `CanvasView` on a `DocumentSession`; a UI test derives from the shared fixture (below).
- **Shared helpers** (`qt/tests/support/`, the static library `xqt-test-support`, linked into every test binary of
  the fork; include them as `"support/TestSupport.h"`): `waitFor(condition, ms)` runs the event loop until the
  condition holds and **fails the test** at the caller's line when it times out (wrap it in `ASSERT_TRUE` to stop
  there); `waitUpTo` is the same without failing, `processEventsFor(ms)` a fixed wait; `readFile`, `writeFile` (makes
  the folders), `gunzip`, `gunzipFile`; `makeTextPdf(path, pageTexts, style)` with `numbered("page", n)`;
  `fixture(u8"load/strokes.xopp")` / `fixturePath(…)` for upstream's read-only fixtures. `writeOgg(path, seconds)` makes a
  recording (`support/Ogg.h`). The other headers there (`SearchHits.h`, `FailingWrites.h`, `FakeNet.h`, `CitationPdfs.h`, `ArxivSamples.h`) are header-only helpers of
  a few binaries. A helper needed by a second file goes there instead of being copied.
- **The UI fixture** (`qt/tests/ui/UiFixture.h`, `xqt::test::UiFixture`): the real window with the engine the app has
  (`src/app/EngineSetup.h`, shared with `main.cpp`: every image provider, `app`). `SetUp` is `makeController()`, what
  the test prepares, then `ASSERT_NO_FATAL_FAILURE(loadWindow({.size = …, .activate = …}))`; `TearDown` is
  `closeApp()`. Helpers: `find<T>(name)` (QObject children), `findItem(name)` (the item tree: a Repeater's
  delegates), `findInScene` (also the popups), `entryOf(menu, name)`, `click`, `key`, `type`, `nextFrame`,
  `scrollIntoView`, `walk`, `sceneRect(item)`, `onPage(x, y)`, `resize(w, h)`, `waitOpened(popup, open)`,
  `until(condition)` (fails on a timeout, `untilMs` by default) and `upTo` (does not), `wait(ms)` (fixed).
- **The handwriting search is off in the UI and shell tests** (their `main.cpp`: `HandwritingSearch::setDefaultEnabled(false)`),
  although the app has it on by default: the documents of unrelated tests are not read in the background. A test of
  the search switches it on (`app.handwriting.enabled`, or `HandwritingSearch::setEnabledIn`) and gives it a
  recogniser (`HandwritingSearch::setFactory` with a `FakeRecognizer`); the `hwr` tests see the app's default.
- **Typst without the Rust library**: a test gives the app a compiler of its own (`TypstControl::setFactory` with
  `support/FakeTypesetter.h`: a paragraph per page place, `#error`, `#warning`, `#endless`). A test that needs the real one
  skips where the library is not built (`typst::library()`); `XQT_RUST_LIBRARY=/none` runs any test without it.
  `qt/scripts/rust-build.sh --test` runs the Rust crate's own tests.
- **QML items a test needs carry an `objectName`.** Find them by it, never by position or text.
- **Canvas tests do not sleep.** The view and its input run on a `ManualClock` (`qt/src/canvas/Clock.h`; give it with
  `view->setClock(clock)` before the `CanvasInput` is made). The fixtures' `processEvents(ms)` move it on with
  `test::passTime` (`qt/tests/canvas/CanvasTime.h`): long presses, flicks, the momentum, the zoom settling and the page
  animations take no real time, and the renders are waited for. Timers outside the canvas (upstream's edge panning of a
  selection, the laser pointer's fading) still run in real time. The canvas item (`DocumentCanvasItem`) runs its
  pointer's timers (a link's moment, the mouse resting) on the clock of its view too: `CanvasItemInputTest` moves a
  `ManualClock` on in its `wait(ms)` (exactly `ms`, and at least as long in real time for Qt Quick's own timers).

- **Wait for a state, not for time.** `until(condition)` / `waitFor(condition)` over a fixed `wait(N)`; a fixed wait is
  either too long or flaky under load. A fixed wait stays only for a duration that is the point (press and hold) or to
  show that something does *not* happen; `XQT_WAIT_LOG=<file>` makes every fixed wait of the UI fixture append
  `<file>:<line> <ms>` to that file, to find where a run waits.
- **The names the QML uses on `app`** are checked against the C++ meta-objects by `QmlApiTest` (`ctest -R QmlApi`):
  a renamed `AppController` member, or one of a sub-object (`app.library.x`, `app.reference.edit.x`), or a name a
  pill reads from its `target` missing on `CanvasActions`, fails there instead of reading `undefined` at run time. A name reached on
  purpose without a C++ member goes into its allowlist with the reason.
- **Only Qt ≤ 6.8 API**, in tests as in the app (the oldest Qt of the CI: Debian 13). No QML property names that
  are JS globals (`console`, …).
- **A test that waits for work at idle priority** (the image workers, the background renders: `SCHED_IDLE` on
  Linux) gets nothing done while `ctest -j$(nproc)` keeps every core busy. Register its suite with `RUN_SERIAL`
  (`XQT_SHELL_IDLE_SUITES` in `qt/cmake/XqtApp.cmake`: the page sketches) rather than waiting longer.
- Fixture files a test needs are written into a `QTemporaryDir` (or read from `qt/tests/<label>/` data folders);
  never write next to the sources.

## Flaky tests

Rerun a failure alone (`ctest -R '<name>' --repeat until-fail:5`) before calling it a flake. The known ones are listed
in [TODO.md](../../../TODO.md), "Flaky tests"; add a new one there with what was seen (load, Qt version, how often).
The CI still repeats a failed test up to twice (`--repeat until-pass:3`); that is to go once the suite is stable.

## Qt 6.8

The CI's Debian job runs Qt 6.8, whose popups, file dialogs and focus behave differently from 6.7 and 6.9 (a closing
popup still takes keys; a menu ignores a click on its button while it fades out; a file dialog is a window of its own).
In the cloud container a Qt 6.8 environment exists:

```sh
source /opt/xqt-env68/cloud-env.env
cmake -S qt -B /home/user/build-qt68 $XQT_CMAKE_ARGS -DXQT_FAST_DEV=ON
cmake --build /home/user/build-qt68 -j3 --target xqt-ui-tests && ctest --test-dir /home/user/build-qt68 -L ui -R '<area>'
```

## Environment variables

| Variable | Effect |
| --- | --- |
| `XQT_BENCH_PDF=<file>`, `XQT_BENCH_SCROLL`, `XQT_BENCH_HYBRID`, `XQT_BENCH_STICKY`, `XQT_BENCH_GEOMETRY` | turn on benchmarks that otherwise skip |
| `XQT_SHOTS=<dir>` | regenerates the README's pictures from the UI tests (also `XQT_GIT_SHOTS`, `XQT_TOOLBAR_SHOTS`, `XQT_STICKY_SHOTS`, `XQT_MATH_SHOTS`) |
| `XQT_UI_AUDIT=<dir>` | the pictures and a report of the UI's screens at 18 window sizes, below |
| `XOJ_UPSTREAM_BIN` | upstream's `xournalpp` for the golden tests and `StickyNoteTest` |
| `XQT_HWR_MODEL`, `XQT_HWR_CTC_MODEL` | run the handwriting tests with a real model folder |
| `XQT_HWR_ROTATION_BENCH=<dir>` (with `XQT_ONNXRUNTIME`) | the built-in model reading the benchmark's handwriting turned to several angles: a table and the line pictures in `<dir>` (`HwrRotationBenchmark`) |
| `XQT_PERF=1` | the running app writes a line a second about the canvas work ([performance-logging.md](../development/performance-logging.md)) |
| `XQT_KEEP`, `XQT_KEEP_PDF=<file>` | keep the PDFs some Markdown tests write, to look at them |

## Looking at the UI

A change of the UI is looked at, not only tested. `AdaptiveAuditTest` walks the app's screens and saves a picture of each
(about 12 s per size for the library's pages and the document's sidebar):

```sh
XQT_UI_AUDIT=/tmp/shots XQT_UI_AUDIT_SIZES=1280x800,412x915 XQT_UI_AUDIT_SCREENS=todos,memos,sidebarTabs \
      build-qt/xqt-ui-tests --gtest_filter='AdaptiveAudit*'
```

- Without `…_SIZES` and `…_SCREENS` it is every screen at every size (about 20 minutes). The names of the screens are the
  `wanted("…")` in `qt/tests/ui/AdaptiveAuditTest.cpp`; a new page or panel gets one there. `report.tsv` lists what lies
  outside the window, what is hidden until scrolled and which buttons are smaller than a finger.
- Off-screen the software renderer draws no shadow layers: raised and highlighted buttons, the "+" of a phone and the
  dialogs have no background in the pictures. That is no bug.

## ThreadSanitizer

The pages are drawn on several threads at once (AGENTS.md, "What the moving parts assume"), so a change to the render
path, the PDF caches or the workers is worth a run under ThreadSanitizer. No CI job runs it. The build takes about 20
minutes on 16 cores, the canvas and shell labels under a minute when there is nothing to report (each report makes it
much slower). A separate build folder, with the same environment:

```sh
T=-fsanitize=thread
cmake -S qt -B build-tsan $XQT_CMAKE_ARGS -DCMAKE_CXX_FLAGS=$T -DCMAKE_C_FLAGS=$T \
      -DCMAKE_EXE_LINKER_FLAGS=$T -DCMAKE_SHARED_LINKER_FLAGS=$T
cmake --build build-tsan -j16 --target xqt-canvas-tests xqt-shell-tests xournal-qt-cli  # (the CLI: the Cli tests)
mkdir -p build-tsan/reports
TSAN_OPTIONS="suppressions=$PWD/qt/tests/tsan.supp detect_deadlocks=0 log_path=$PWD/build-tsan/reports/tsan" \
      ctest --test-dir build-tsan -j16 -L '^(canvas|shell)$' --timeout 900
```

- `XQT_FAST_DEV=ON` works with it (`-g1` keeps the line numbers, lld links it). The conda-forge gcc (15) ships
  `libtsan`; an older one (gcc 11) needs `setarch $(uname -m) -R` in front of each binary on Linux 6.x and reports false
  races on `pthread_cond_clockwait`.
- `detect_deadlocks=0`: TSan's lock-order checker stops with an internal CHECK (more than 64 recursive locks held by
  one thread, inside the uninstrumented libraries) and the test hangs, e.g. TextDocumentTest about 1 in 3 runs.
- A report makes the test fail (exit code 66): `ctest` lists the tests with reports, `log_path` keeps one file per
  process. Without `log_path` the report goes to the test's output (`--output-on-failure`, or run the binary with
  `--gtest_filter`).
- [`qt/tests/tsan.supp`](../../tests/tsan.supp) suppresses what TSan cannot judge, each with its reason: Qt, cairo,
  poppler, glib and Pango are prebuilt without TSan, so their own synchronisation is invisible. Among them every
  hand-off through a `QThreadPool` and every call queued to another thread: **pool jobs are not checked against the
  thread that started them** (that needs a Qt built with `-sanitize thread`). The render threads (`RenderService`,
  `std::thread` and `std::mutex`) are checked fully.
- Some shell tests fail under TSan for reasons of their own, with no report:
  `RecoveryTest.fatalSignalSavesModifiedDocuments` always (a death test: TSan's signal handling in the forked child);
  at times the time limit of `PastedPdfPages.aPastedPageIsDrawnOnTheCanvasAtOnce` and the render count of
  `Thumbnails.keptWithinTheMemoryLimit` (TSan makes the code 5 to 15 times slower); and
  `PageFilesTest.aProtectedDocumentIsExtractedProtectedAndNeverAsXopp` as in a normal build (TODO.md, "Flaky tests").
- A race in `qt/` code is fixed with the run that showed it (or a test that shows it), not suppressed. What is too big
  to fix at once goes to [TODO.md](../../../TODO.md).

Last run (2026-10-08, the canvas and shell labels): clean with the suppressions, after the fixes of `qt/canvas-rest`
(a closed document window outliving the services, the laser pointer's view read after it went, the page size read
without the lock in a render, page links rewritten and a text marked as edited under the shared lock, and the file
name that qpdf's writer keeps).
