# Windows

The desktop app, built for Windows x64 on GitHub Actions and published two ways: an installer
(`xournal-qt-<version>-windows-setup-x64.exe`, for the user who runs it, no admin rights, updates an installed
version: [The installer](#the-installer)) and a portable folder in a zip (unpack it and start `bin\xournal-qt.exe`).
What is left for later is in [windows-roadmap.md](windows-roadmap.md).

## Getting the zip and the installer

The workflow **xournal-qt Windows** ([.github/workflows/xqt-windows.yml](../../../.github/workflows/xqt-windows.yml))
runs when it is started by hand (Actions → "xournal-qt Windows" → "Run workflow", any branch), for every push to
the branches `qt/windows-build`, `qt/windows-feel` and `qt/windows-installer`, and from the release workflow, which
puts the zip and the installer into every release as `xournal-qt-<version>-windows-x64.zip` and
`xournal-qt-<version>-windows-setup-x64.exe` ([releasing.md](releasing.md)). Its run page has the artifacts:

| Artifact | What |
|---|---|
| `xournal-qt-windows-x64` (downloads as `xournal-qt-windows-x64.zip`) | the program folder `xournal-qt/` |
| `xournal-qt-windows-setup-x64` | the installer, `xournal-qt-<version>-windows-setup-x64.exe` |
| `smoke-test` | what the smoke test wrote: `app.png` (the app's window, off-screen), the exports, a log per step |
| `installer-test` | what the installer test wrote: a log per step, `opened-by-type.png` (the app started by a `.xopp`) |
| `build-logs` (only when the run failed) | configure, build and deploy logs, `CMakeCache.txt`, CMake's configure log |

Artifacts are kept for 90 days (GitHub's default).

## Running it

1. Unpack the zip anywhere (a folder of your own, not `C:\Program Files`, which needs admin rights to write).
2. Start `xournal-qt\bin\xournal-qt.exe`. The program is not signed: SmartScreen may ask first ("More info" → "Run
   anyway").

Keep the folder together; the program finds everything relative to `bin\`:

```
xournal-qt/
  bin/                xournal-qt.exe, xournal-qt-cli.exe, Qt and MinGW DLLs, Qt plugins (platforms/, styles/,
                      imageformats/, iconengines/, tls/), qml/ (QML modules), qt.conf
  share/xournal-qt/   page templates, palettes, icons
  share/poppler/      poppler's encoding data
  lib/gdk-pixbuf-2.0/ gdk-pixbuf's image loaders
  etc/fonts/          fontconfig's configuration
  README.txt
```

Where the program keeps things:

| What | Where |
|---|---|
| Settings (`settings.xml`), recent files, the session journal, reading positions | `%LOCALAPPDATA%\xournal-qt` |
| Caches (stand-ins, covers, a library's cache when kept in the app cache), autosaves of unsaved documents | `%LOCALAPPDATA%\cache\xournal-qt` |
| Fontconfig's configuration (written at every start) and font cache | `%LOCALAPPDATA%\cache\xournal-qt\fontconfig` |
| Recordings, the app's stickers and templates | `%APPDATA%\xournal-qt` |
| The default library | `Documents\Xournal_Libraries\Default` |

Every file, and why the folders are these: [data-on-disk.md](../architecture/data-on-disk.md).

## The installer

`xournal-qt-<version>-windows-setup-x64.exe` installs the same program folder as the zip. It is an NSIS installer,
adapted from upstream's (`windows-setup/xournalpp.nsi`, which stays as it is): the script is
[qt/packaging/windows/xournal-qt.nsi](../../packaging/windows/xournal-qt.nsi), built by
[qt/scripts/windows-installer.sh](../../scripts/windows-installer.sh) and tried by
[qt/scripts/windows-installer-test.sh](../../scripts/windows-installer-test.sh).

- **For the user who runs it**, without admin rights: into `%LOCALAPPDATA%\Programs\xournal-qt` (the folder can be
  chosen; `xournal-qt` is added to a folder chosen without it), every registry entry under `HKCU`. So an update never
  asks for admin rights, and there is one install per user, never two to choose between.
- **Every name is xournal-qt's own** (`Software\xournal-qt`, the uninstall entry `xournal-qt`, the file types
  `xournal-qt.xopp`, `xournal-qt.xoj`, `xournal-qt.pdf`), so it installs next to Xournal++. Upstream's script uses
  `Xournal++` for all of them and, unchanged, would have run Xournal++'s uninstaller as its "previous version".
- **What it adds**: the Start menu entry "Xournal Qt" (and a desktop shortcut, a component that is off by default);
  `xournal-qt` for Win+R (App Paths); Apps → Installed apps (version, size, uninstall); "Open with" for `.xopp`,
  `.xoj` and `.pdf`; Settings → Default apps lists the app with those three types (`RegisteredApplications`,
  `Software\xournal-qt\Capabilities`). The icons are in `xournal-qt.exe` (below).
- **Components**: "Open .xopp and .xoj files with Xournal Qt" (on; it sets the two types' default under
  `HKCU\Software\Classes`, which a choice the user made in Windows' "Open with → Always" still overrides), "Desktop
  shortcut" (off), "Make Xournal Qt the default PDF app" (off). An update offers the choices of the last install.
- **The default PDF app**: Windows lets only the user choose it. Since Windows 8 a default that a program writes is
  ignored and reset (the choice is kept in `UserChoice` with a hash only Windows' own dialogs write). So the
  component does what a program can: the app is registered for `.pdf`, and at the end the installer says so and opens
  `ms-settings:defaultapps?registeredAppUser=xournal-qt`, Xournal Qt's page in Settings → Default apps (Windows 11;
  Windows 10 opens the Default apps page), where one click on `.pdf` chooses it. A silent install (`/S`) does not
  open Settings.
- **Updates**: the installer finds the installed version (`HKCU\Software\xournal-qt`: `InstallDir`, `Version`) and
  installs into its folder, skipping the licence and folder pages. It first removes the old version's program files
  (`bin\`, `share\`, `lib\`, `etc\`, the README and the .bat): the DLLs and Qt plugins differ between versions, and a
  stale one left in `bin\` can break the start. It does not run the old uninstaller, which would delete the file
  types, after which Windows forgets the user's choice of default PDF app. `windows-installer.sh` refuses a program
  folder whose top-level entries the script does not remove (a new folder must be added to `RemoveProgramFiles`).
- **An older version over a newer one** asks first; silently it is refused (exit code 3). Reinstalling the same
  version works.
- **While Xournal Qt runs** (its `.exe` or the CLI's in the install folder are open: Windows refuses to open a
  running program for writing), the installer and the uninstaller ask to close it and retry. Silently, the
  installer waits 10 s, then gives up without changing anything (exit code 4).
- **The uninstaller** removes the program folder, the shortcuts and its registry entries, and of the file types'
  defaults only those that still name Xournal Qt.
- **Never touched**, by an update or the uninstaller: the settings (`%LOCALAPPDATA%\xournal-qt`), the caches, the
  recordings and the libraries.
- **Silent** (for scripts, and a later update check in the app): `setup.exe /S` installs or updates with the
  defaults (or the last install's choices), `/D=<folder>` (last, unquoted) chooses the folder of a first install,
  `"%LOCALAPPDATA%\Programs\xournal-qt\Uninstall.exe" /S` uninstalls.
- **Not signed** yet: SmartScreen asks before the installer runs ("More info" → "Run anyway"), as for the zip.

**The icons and the version of `xournal-qt.exe`**: [qt/packaging/windows/xournal-qt.rc.in](../../packaging/windows/xournal-qt.rc.in)
(configured and compiled with `windres` by `XqtApp.cmake` on Windows) puts two icons into the program: the program's
(0, from `qt/packaging/xournal-qt.svg`), which Explorer, the taskbar and Alt+Tab show before the window sets its own,
and the `.xopp` / `.xoj` document icon (1, upstream's `ui/pixmaps/application-x-xopp.svg`), which the file types
name. Explorer's Properties → Details show the version. The `.ico` files are committed;
`python3 qt/packaging/windows/make-icons.py` makes them again after an SVG changed (librsvg through PyGObject).

**The CI** (`xqt-windows.yml`) builds the installer after the deploy step with the runner's NSIS and publishes it,
then `windows-installer-test.sh` runs it silently on the runner: an install (files, registry entries, Start menu,
the installed CLI), a `.xopp` opened through its file type (`cmd /c start`, as a double-click: the installed app
starts and saves a screenshot), an update refused while the app runs, an update over an "older" version (its stale
files are gone, a `.xopp` default of another program and the choice to leave it stay, the settings stay), a
downgrade refused, and the uninstall (everything of its own gone, the other program's default and the settings
kept). What only a person at a Windows machine sees (the pages, Settings → Default apps, SmartScreen) is in the
[device checklist](../testing/device-checklist.md).

**Building it elsewhere**: `windows-installer.sh` also runs on Linux with Debian's or Ubuntu's `nsis` package (or
`MAKENSIS=<makensis>`): that compiles the script with warnings as errors, which checks it, but cannot run it.

`bin\xournal-qt-cli.exe` is the command line tool (`xournal-qt-cli file.xopp --create-pdf=out.pdf`, as upstream's
`xournalpp --create-pdf`); it runs in a terminal.

## Text and fonts

**Pango draws with its fontconfig backend on Windows, not its Windows one.** The CI smoke test found that Pango's default backend on Windows, `win32` (DirectWrite), kills the process as soon as text is
drawn into an image surface: a PNG export of a document with text, the page rasters and thumbnails of the app. The
process ends with a fatal NTSTATUS and prints nothing (MSYS2 shows exit code 127). Text into a PDF worked, and so
did everything with `PANGOCAIRO_BACKEND=fc`, which is what Linux uses as well.

So the app and the CLI start with ([WindowsFonts.cpp](../../src/app/WindowsFonts.cpp)):

- `PANGOCAIRO_BACKEND=fc`, and `FONTCONFIG_FILE` pointing to a `fonts.conf` of their own, written at every start to
  `%LOCALAPPDATA%\cache\xournal-qt\fontconfig\` (the cache folder, `XDG_CACHE_HOME` when set). It lists
  `C:\Windows\Fonts` and the user's own fonts (`%LOCALAPPDATA%\Microsoft\Windows\Fonts`), puts fontconfig's cache
  in the same folder, and includes the rules of the program folder's `etc\fonts\conf.d`. The app (not the CLI) also
  lists its own fonts (`share\xournal-qt\fonts`: the colour emoji font, `qt/resources/fonts/README.md`) with the
  rule that takes emoji from it, so text boxes and Markdown show Noto's emoji, not Segoe's.
- The generic names that Xournal++ files carry map to the fonts Pango's Windows backend and upstream Xournal++ on
  Windows use, so that text boxes keep their size and line breaks: Sans → Arial, Serif → Times New Roman,
  Monospace → Courier New.
- Paths in that file and in `FONTCONFIG_FILE` are 8.3 short names where the drive has them: fontconfig opens files
  with the ANSI functions, and a user name with an umlaut would otherwise break them.
- The app loads fontconfig's configuration and fonts on a background thread right at start. The first start builds
  the font cache (a scan of `C:\Windows\Fonts`, a few seconds), in parallel with the window coming up rather than
  in front of the first page with text; later starts read the cache.
- Nothing of this happens when `PANGOCAIRO_BACKEND` or `FONTCONFIG_FILE` is set already. `XQT_WIN_PANGO_WIN32=1`
  leaves Pango's default (the win32 backend) to try it again; the smoke test does so in every run, for information,
  and `text-probe` runs Pango's default without the app around it (under gdb when it dies, for a report upstream).

## Pen input

Qt reads the pen through Windows Ink (`WM_POINTER`) and hands it to the app as tablet events with pressure and tilt;
the canvas takes them in `DocumentCanvasItem::eventFilter` and `CanvasInput::tabletEvent`, as on Linux. The pressure
sets the width when Settings → "Pressure changes the line width" is on (the default).

**On a Surface Pro 8 every stroke had the same width.** The path from a tablet event's pressure to the
stroke is tested (`CanvasItemInputTest.thePensPressureReachesTheStroke`), so the question is what Windows and Qt
send. For that there is an input log:

- **`xournal-qt-debug.bat`** in the zip (next to `bin\`): double-click it, draw a few strokes with the pen (light and
  hard), touch the page with a finger, click with the mouse, then close Xournal Qt. The log opens in Notepad; it is
  `input-log.txt` next to the .bat. It also starts a window of its own when Xournal Qt is running already.
- By hand, in a terminal: `set XQT_LOG_INPUT=1`, `set QT_FORCE_STDERR_LOGGING=1`, then
  `bin\xournal-qt.exe 2> input-log.txt`.

`XQT_LOG_INPUT=1` writes to stderr, for each press of the pen, a finger or the mouse, the first five moves of the
stroke, its release and the pen's proximity: the event, the device (name, type, pointer type, capabilities),
position, pressure, tilt, rotation, buttons, for mouse events whether they are real or made from a pen or finger,
and what the canvas does with it ("pen, its pressure sets the width", "mouse, no pressure", "passed on"). The .bat
adds Qt's own tablet and input device messages (`QT_LOGGING_RULES=qt.qpa.input.tablet.debug=true;...`). Off, the log
costs one test of a flag per event.

What to look for: pen strokes that arrive as `MouseButtonPress` with `type=Mouse` (the pen as a mouse: no pressure),
`pressure=` the same in every line (Qt gives 0.5 when Windows reports no pressure for the pen), `caps=` without
`Pressure`, or "pressure ignored" (the setting is off).

## How the build works

**Toolchain: MSYS2 UCRT64**, the one upstream Xournal++ builds its Windows installer with. GLib, Cairo, Pango,
poppler, qpdf, libxml2, libzip, gdk-pixbuf and Qt 6 are prebuilt `mingw-w64-ucrt-x86_64-*` packages, so nothing is
compiled but the app. The fallback, if MSYS2 ever gets in the way, is QField's route: MSVC with vcpkg, reusing the
manifest [qt/vcpkg.json](../../vcpkg.json) of the Android build.

The workflow's steps:

1. **MSYS2** (`msys2/setup-msys2`, `UCRT64`, updated): `toolchain`, `cmake`, `ninja`, `ccache`, `glib2`, `cairo`,
   `pango`, `gdk-pixbuf2`, `poppler`, `qpdf`, `libxml2`, `libzip`, `zlib`, `qt6-base`, `qt6-declarative`,
   `qt6-svg`, `qt6-shadertools` (the shader of dark pages, qt/docs/features/dark-pages.md), `qt6-multimedia` (the microphone
   and the speaker of the audio recordings, [audio.md](../features/audio.md)). The step after it prints the versions and where
   Qt's tools are.
2. **Configure**: `cmake -S qt -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DXQT_BUILD_TESTS=OFF
   -DXQT_BUILD_SPIKES=OFF -DXQT_BUILD_CLI=ON -DXQT_REQUIRE_AUDIO=ON` (without Qt Multimedia the configure step fails
   rather than build a zip without recording). The dependencies are found as on the other platforms
   ([XojDeps.cmake](../../cmake/XojDeps.cmake)): libxml2, libzip and qpdf as CMake packages, the GNOME libraries through
   pkg-config, and on Windows also libintl (gettext is not part of the C library there).
3. **Build** with ccache (its folder is cached between runs), `ninja -k 0`: it keeps going after an error, so one run
   lists every file that does not compile. The errors are repeated at the end of the step and in the run's summary.
4. **Deploy** ([qt/scripts/windows-deploy.sh](../../scripts/windows-deploy.sh)):
   - `cmake --install` (the program, the CLI, `share/xournal-qt`);
   - `windeployqt --qmldir qt/src/app/qml`: Qt's DLLs and plugins and the QML modules the QML files import. When
     windeployqt is missing or fails, the script copies Qt's plugin folders and the QML modules the app imports
     (`QtQml`, `QtQuick` with Controls, Material, Layouts, Dialogs, ...) by hand, and says so as a warning;
   - the SVG image and icon plugins (the icons are SVG files, and the program does not link Qt Svg itself, so
     windeployqt would leave them out), the off-screen platform plugin (for scripted runs);
   - Qt Multimedia's media plugins (`bin\multimedia\`: FFmpeg and Media Foundation players, which windeployqt adds
     because the program links Qt Multimedia) are removed again: the recordings need only `Qt6Multimedia.dll`, whose
     audio devices use WASAPI. So FFmpeg's DLLs (GPL-built in MSYS2, tens of MB) are not in the zip;
   - ONNX Runtime for the handwriting search ([releasing.md](releasing.md#handwriting-onnx-runtime-and-the-model)):
     Microsoft's `onnxruntime.dll` (pinned in `qt/packaging/onnxruntime.env`, fetched and checked by
     `qt/scripts/onnxruntime-fetch.sh`; `unzip` from MSYS2) into `bin\`, where the app looks first (Windows 11 has an
     older `onnxruntime.dll` of its own in System32, which is never used). It is built with Visual C++ and imports
     `MSVCP140*.dll` and `VCRUNTIME140*.dll`, which a fresh Windows may lack: those go into `bin\` too, from Visual
     Studio's redistributable folder on the runner (`vswhere`; app-local deployment). Its licence files go to
     `share\doc\xournal-qt\onnxruntime\`; the models (`share\xournal-qt\hwr-models\`) come with `cmake --install`;
   - `bin\qt.conf`, so that Qt looks for plugins and QML modules next to the program;
   - the data of poppler, gdk-pixbuf and fontconfig;
   - every DLL from MSYS2 that any `.exe` or `.dll` in the folder imports, recursively (read with `objdump -p`;
     nothing is run), and a final check that every import is in `bin\` or part of Windows.
5. **Publish** the folder as the artifact `xournal-qt-windows-x64`.
6. **Smoke test** ([qt/scripts/windows-smoke.sh](../../scripts/windows-smoke.sh)), with a `PATH` of Windows alone so
   that a DLL missing from the folder shows here: the CLI's `--version`; exports chosen to tell apart what fails
   (strokes to PNG: raster without text; text to PDF: text without raster; text to PNG: both; images to PDF; a PDF
   background to PDF); then the app itself, off-screen with Qt Quick's software renderer, opening a library and a
   document and saving a screenshot of its window after 5 s. Last, `text-probe` ([qt/tools/text-probe.c](../../tools/text-probe.c)),
   Pango and Cairo alone drawing text into a PNG and a PDF with the folder's DLLs, with each of Pango's font backends
   and with and without the UTF-8 C locale. Then recording: `Qt6Multimedia.dll` is in `bin\` (its imports are
   listed), no media plugin and no FFmpeg DLL is, and `xournal-qt --audio-info` says "recording: available (Qt
   Multimedia …)" (the runner has no microphone; the devices it lists are for information). Last, handwriting:
   `onnxruntime.dll` and the Visual C++ DLLs it imports are in `bin\` (checked by name: the runner has them in
   System32, so the clean `PATH` alone would not notice), every model of `qt/resources/hwr/` is in the folder file for
   file (`qt/scripts/hwr-package-check.sh`), and `xournal-qt --hwr-info` finds the runtime and the models and reads
   its sample (exit code 0).

   A step that fails runs again under **gdb** (`<step>.gdb.log`: the backtraces of every thread, stopped at the
   crash, `abort()` or `exit()`, and the loaded DLLs; the build has `-g1` for function names). A failing text export
   also runs with `FC_DEBUG=1 G_MESSAGES_DEBUG=all`, with Pango's fontconfig backend (`PANGOCAIRO_BACKEND=fc`), and
   without the UTF-8 C locale (`XQT_NO_UTF8_LOCALE=1`); a failing app with `QT_DEBUG_PLUGINS=1 QML_IMPORT_TRACE=1`,
   the same variants, and without a document. MSYS2 reports a Windows program's fatal NTSTATUS as exit code 139
   (access violation) or 127 (anything else: stack overflow, heap corruption, `__fastfail` from `abort()` or an
   invalid C runtime parameter, a DLL that cannot be loaded).

The unit tests are not built on Windows yet: they use POSIX headers and `/proc` in places (see the roadmap).

### What the code does differently on Windows

| Where | Linux | Windows |
|---|---|---|
| [WindowsFonts.cpp](../../src/app/WindowsFonts.cpp), at start of the app and the CLI | fontconfig is Pango's only backend | Pango's fontconfig backend with a configuration of our own (see "Text and fonts") |
| [WindowsSetup.cpp](../../src/app/WindowsSetup.cpp), at start | – | The C library's character set becomes UTF-8 (`setlocale(LC_CTYPE, ".UTF-8")`): libstdc++'s `std::filesystem` converts narrow strings with it, and the app hands it UTF-8 everywhere (`QString::toStdString`, GLib, the core). Without it a path with an umlaut would be read in the ANSI code page. `XDG_CONFIG_HOME`, `XDG_DATA_HOME` and `XDG_CACHE_HOME` point to Qt's generic folders unless set: GLib reads them on Windows too, and its default cache is the Internet Explorer cache folder |
| Single instance ([SingleInstance.cpp](../../src/shell/SingleInstance.cpp)) | a local socket named after the uid | a named pipe named after a hash of the Windows user (pipes are shared by all users of a machine) |
| Crash recovery ([SessionRecovery.cpp](../../src/shell/SessionRecovery.cpp)) | signal handlers; other instances are checked in `/proc` | also an unhandled-exception filter (access violations arrive as structured exceptions), chained to MinGW's; other instances are checked with `QueryFullProcessImageNameW`. No `SIGBUS` |
| Printing ([PdfPrinting.cpp](../../src/shell/PdfPrinting.cpp)) | the PDF goes to `lp` as it is | no spooler takes a PDF: poppler draws each page into an image of at most 300 dpi, which Qt's print engine sends to the printer chosen in the Windows print dialog |
| "Show in file manager" ([SystemApps.cpp](../../src/shell/SystemApps.cpp)) | D-Bus `FileManager1.ShowItems` | `explorer /select,<file>`. D-Bus is Linux only |
| Memory size ([CanvasMemory.cpp](../../src/canvas/CanvasMemory.cpp)) | `sysconf` | `GlobalMemoryStatusEx` |
| Background render threads ([RenderService.cpp](../../src/render/RenderService.cpp)) | `SCHED_IDLE` | `THREAD_PRIORITY_IDLE` |
| CLI arguments ([cli/main.cpp](../../cli/main.cpp)) | `argv` | the UTF-8 command line (`g_win32_get_command_line`) |
| CMake | strict C++20 | gnu++20 (MinGW's headers hide `M_PI` and POSIX names under strict C++), `NOMINMAX`, 8 MB thread stacks as on Linux (MinGW's default is 2 MB), a GUI executable (`WIN32_EXECUTABLE`), `-Wa,-mbig-obj` (large translation units), no desktop files or `.deb` |

## Building it on a Windows machine

The same steps work in an MSYS2 UCRT64 shell (install MSYS2 from msys2.org, open "MSYS2 UCRT64"):

```sh
pacman -S --needed mingw-w64-ucrt-x86_64-{toolchain,cmake,ninja,ccache,glib2,cairo,pango,gdk-pixbuf2,poppler,qpdf,libxml2,gmp,mpfr,libzip,zlib,qt6-base,qt6-declarative,qt6-svg,qt6-shadertools,qt6-multimedia}
cmake -S qt -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DXQT_BUILD_TESTS=OFF -DXQT_BUILD_SPIKES=OFF
cmake --build build
./build/xournal-qt.exe                                      # from the build tree, with MSYS2's DLLs on the PATH
qt/scripts/windows-deploy.sh build dist/xournal-qt          # the portable folder
qt/scripts/windows-smoke.sh dist/xournal-qt smoke           # its smoke test
```

## Known limitations of this first build

- **Tried on a real machine**, a Surface Pro 8 with Windows 11: it runs. Of the two
  problems found, "Downloads folder (quick library)" failing with "cannot open c//" is fixed (a URL made as
  "file://" + path; paths and URLs are converted with `QUrl::fromLocalFile` / `xqt::localPathOf` now).
- **Pen pressure** did not change the width on the Surface Pro 8; see "Pen input" for the log that shows why. The
  eraser end, palm rejection and latency are untested.
- **No installer**, no Start menu entry, no file associations, no program icon in Explorer (the window has its icon).
- **Not signed**: SmartScreen warns.
- **Printing** sends images (at most 300 dpi), not the PDF: larger print jobs and no vector output on the printer.
- **Replacing a file that is open**: saving a hybrid PDF, the pasted-pages PDF and a few caches renames a new file
  over the old one while it may still be open (poppler keeps its PDF open). Windows refuses that where Linux does
  not; saving such a document may fail until this is handled (TODO.md, "Windows: writing into a PDF renames over it").
- **Paths**: the code joins paths with `std::filesystem`, which is fine, but a few places build or compare path
  strings with `/`. Library folders, the `.assets` folders of Markdown files and links between documents need a
  check with backslashes and with drive letters.
- **Recording** has not been tried on Windows yet (device checklist): the microphone through WASAPI, Windows's
  privacy switch for desktop apps (off: the microphone cannot be opened and the recording says so), and whether
  `Qt6Multimedia.dll` starts on Windows N editions without the Media Feature Pack.
- **Markdown code blocks** have no syntax colours (KSyntaxHighlighting is not installed in the CI yet).
- **The unit tests** do not build on Windows yet.
- **Pango's Windows font backend is not used** (it dies drawing text into images, see "Text and fonts"); fontconfig
  does not know Windows' font fallback for scripts the chosen font lacks as well as DirectWrite does. The first
  start scans the Windows fonts for a few seconds.
