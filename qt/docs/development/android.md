# Android

The desktop app, built for Android (arm64-v8a) as a debug-signed APK that installs with `adb install` or by opening
the file on the phone. No mobile UI yet: the first target is the author's Galaxy Fold 7 (Android 16, API 36) with a
mouse and a keyboard. What is left for later is in [android-roadmap.md](android-roadmap.md).

## Build

```sh
qt/scripts/android-build.sh          # C dependencies (vcpkg), configure, APK
qt/scripts/android-build.sh deps     # only the dependencies (vcpkg, then KSyntaxHighlighting)
qt/scripts/android-build.sh ksyntax  # only KSyntaxHighlighting
qt/scripts/android-build.sh apk      # only configure + build (after deps)
```

The APK lands in `build-android/android-build/build/outputs/apk/debug/android-build-debug.apk` (about 94 MB: the
native libraries are stored uncompressed, as Android wants for loading them in place).

The script wraps the preset `android-arm64-debug` in [qt/CMakePresets.json](../../CMakePresets.json)
(`cmake --preset android-arm64-debug && cmake --build build-android --target apk` does the same with the default
paths). Every heavy step runs with at most 4 jobs (`XQT_JOBS`), at `nice 15`, and in a systemd user scope with
`MemoryMax=6G` (`XQT_MEM`) and a CPU quota of 4 cores, so that the machine stays usable. Gradle gets at most 4
workers and no daemon.

Measured on an 8-thread laptop, with 4 jobs:

| Step | Time |
|---|---|
| Dependencies, first build (55 vcpkg packages, host tools included) | about 17 min |
| Dependencies again from the binary cache (`~/.cache/vcpkg/archives`), e.g. in a new worktree | 7 s |
| KSyntaxHighlighting (download, ECM, the host indexer, the Android library) | about 1 min |
| App, clean native build + APK, without ccache | 8 min 14 s (Gradle: 22 s) |
| After changing one `.cpp` file (compile, link, Gradle) | 15 s |
| After changing only the manifest (Gradle) | 80 s |

### Tools

| Tool | Where (defaults of the script and the preset) | Why this version |
|---|---|---|
| Qt 6.11.2 for Android (`android_arm64_v8a`) and desktop (`gcc_64`, the host tools) | `~/Qt/6.11.2` (installed with `aqt`) | |
| Android NDK r27c (27.2.12479018) | `~/Android/Sdk/ndk` | Qt 6.11's binaries are built with it (Clang 18) |
| Android SDK: platform 36, build-tools 36.0.0, platform-tools | `~/Android/Sdk` | AGP 9.0 (Qt 6.11's Gradle template) wants build-tools 36 |
| JDK 17 | `~/.local/jdk-17` (`XQT_JAVA_HOME`) | Gradle 9.3 / AGP 9.0 run on 17; Qt documents 21. A newer desktop JDK in `JAVA_HOME` (GraalVM 25 here) breaks `jlink` of the Android platform, so the script does not use `JAVA_HOME` |
| vcpkg | `<workspace>/vcpkg` (`VCPKG_ROOT`), cloned by the script if missing | pinned by `builtin-baseline` in `qt/vcpkg.json` |
| bison, autoconf-archive | `<workspace>/vcpkg/host-tools` | built by the script when missing (no root needed): gettext's and gperf's host builds need them |

Other paths: set `ANDROID_SDK_ROOT`, `ANDROID_NDK_ROOT`, `QT_ANDROID`, `QT_HOST`, `VCPKG_ROOT`, `XQT_JAVA_HOME`,
`XQT_ANDROID_BUILD` for the script, or write a `CMakeUserPresets.json` that inherits `android-arm64-debug`.

## Install and run

```sh
adb install -r build-android/android-build/build/outputs/apk/debug/android-build-debug.apk
adb shell am start -n org.xournalqt.app/.XournalActivity
adb logcat --pid=$(adb shell pidof org.xournalqt.app)       # the app's log (Qt warnings have the tag "default")
```

Logging categories go in through the launch intent (the APK is debuggable; `extraenvvars_<NAME>` sets `<NAME>` before
Qt starts). The on-screen keyboard, for example: what Qt's Android input does (`qt.qpa.input.methods`, "@@@ COMMIT"
and so on), where the focus goes (`qt.quick.focus`) and what the page gets and answers (`xqt.input.text`):

```sh
adb shell "am start -n org.xournalqt.app/.XournalActivity --es extraenvvars_QT_LOGGING_RULES \
  'qt.qpa.input.methods=true;qt.quick.focus=true;xqt.input.text=true'"
```

(The quotes matter: the phone's shell splits at the semicolons otherwise. The app must not be running already.)
What the keyboard needs from the page (found on the Fold 7): the focus stays on it while text is
written (a closing popup gives the focus back to its button or the window: the page takes it back), it has a Qt
property `inputMethodHints` (else Qt's Android input drops every letter; only Enter arrives), reset() when it starts
taking text (the keyboard binds again), an explicit show() on a tap, and `ImEnterKeyType` Default for a multi-line
text (Return makes Enter the "done" key, which closes the keyboard).

Or copy the APK to the phone and open it (allow installing from the file manager). The app is "Xournal Qt",
package `org.xournalqt.app`. A document can be opened at start from adb (debug builds only):
`adb shell am start -S -n org.xournalqt.app/.XournalActivity -e applicationArguments <path>`.

**Where the documents are.** The libraries live in the phone's own
`Documents/Xournal_Libraries` (`/storage/emulated/0/Documents/Xournal_Libraries/Default` for the default library;
the folder comes from `Environment.getExternalStoragePublicDirectory`, [Library.cpp](../../src/shell/Library.cpp)
`PlatformFolders`). There file managers and sync apps (Syncthing) see them, and they stay when the app is uninstalled
(VISION: the app keeps no hostage data). The app reads and writes there with "All files access", so until it has
that, the libraries are in the app's own folder, `/storage/emulated/0/Android/data/org.xournalqt.app/files/
Documents/Xournal_Libraries`, which Android deletes with the app. Which of the two is in use is
`Library::home()`: the phone's folder once the libraries were moved there (the setting `librariesHome` = `shared`)
and while the app has the access; else the app's folder (`AppController::chooseLibrariesHome`, at every start).
- **Moving them.** At the first start, and at later starts while the libraries are in the app's folder, a dialog
  says where they belong and asks for "All files access" ("Keep libraries on the phone?"). Continue shows
  Android's page for the access; back with it, the libraries move in the background
  ([LibraryMigration](../../src/shell/LibraryMigration.h)): every file is copied into a hidden
  `.xqt-moving-<name>` folder next to its place, read back and compared (size and SHA-1), and only when all of it
  arrived do the folders get their names and the app switches over. Recent files, the library shown, the reading
  positions and title pages, the library's settings and its cache (covers, search index), the session journal
  (open tabs), the open tabs themselves and the last folders of the file dialogs follow. The old copies are deleted
  last, each only if it is still the file that was copied (size and time); a file changed meanwhile stays. If the
  app is ended before that, the next start finishes it (`library-move.json` in the config folder). A library whose
  name is taken in the phone's folder becomes "Name (2)" (never merged); an empty one is not moved. A failure (no
  space, a file that cannot be read, a copy that differs, a file changed during the move) removes the copies and
  leaves the libraries where they were, in use, with a message saying so.
- **"Not now"** keeps the libraries in the app's folder; the offer does not come at the start again, but a note on
  the home screen stays ("Libraries are inside the app and are deleted when it is uninstalled"); tapping it asks
  again. Without the access later (turned off in the settings) the app works in its own folder again and the note
  comes back; the libraries in the phone's folder are used again as soon as the access is back (also when it was given for
  another folder, e.g. the Downloads quick library, while the app's folder has nothing to move).
- **Uninstalling** asks whether to keep the app's data (`android:hasFragileUserData`): kept, the settings, reading
  positions and recent files are there again after installing anew (and a library still in the app's folder).
- **Installed again**: the libraries are still in `Documents/Xournal_Libraries`. The app starts in its (new, empty)
  folder with the offer; with the access given there is nothing to move, and the phone's folder is used at once.
- Files can be put into a library with `adb push <file> /sdcard/Documents/Xournal_Libraries/Default/` or over USB.
- The library cache stays in the app's cache: it goes with the app and is read again.
- **Downloads.** The Downloads quick library (library menu) is the phone's `Download` folder, where browsers and
  mail apps put files (the app's own Download folder stays empty). Without "All files access" tapping it explains
  and asks for the access first, then opens it.

**Files from other apps.** "Open with" (a PDF, a `.xopp` or `.xoj`, a `.md` or `.txt`, an image in a file
manager, a mail or a browser's downloads) and the share sheet (one file or several) hand the app `content://` URIs.
A copy of each goes into the library, in the folder **"Opened"** (created when needed), and opens as a tab; a small
note at the bottom says where the copy is. A file with the same name and size already there is that copy: it opens
again instead of being copied twice (another file of the same name is copied as "name (2)"). Text shared without a
file (a link from a browser) is refused with a message. Files handed over while the app runs open in the running
window (the activity is `singleTask`). The activity is Qt's with this added: `org.xournalqt.app.XournalActivity`
([qt/packaging/android/src](../../packaging/android/src/org/xournalqt/app/XournalActivity.java)), the native side is
[AndroidActivity.cpp](../../src/app/AndroidActivity.cpp) and `AppController::receiveFiles`; the copy is made by
[ContentFiles](../../src/shell/ContentFiles.h), so nothing after it sees a `content://` URI. Testing from adb:

```sh
adb shell am start -a android.intent.action.VIEW -d content://media/external/file/<id> -t application/pdf \
    --grant-read-uri-permission -n org.xournalqt.app/.XournalActivity    # the id: adb shell content query ...
adb shell am start -a android.intent.action.SEND -t application/octet-stream \
    --eu android.intent.extra.STREAM file:///storage/emulated/0/Android/data/org.xournalqt.app/files/<file> \
    -n org.xournalqt.app/.XournalActivity
```

(`am` grants no read access to a `content://` URI in `EXTRA_STREAM`, only to the intent's data; real share sheets
put the URI into the clip data, which carries the grant. So test SEND with a file of the app's own folder.) While
the phone is locked the app's event loop is paused: a file handed over then opens when it is unlocked.

**The launcher's shortcuts.** A long press on the app's icon offers "Quick note", "New memo" and "New to-do" (static shortcuts,
[res/xml/shortcuts.xml](../../packaging/android/res/xml/shortcuts.xml); they can be dragged to the home screen). The first one's intent
(action `org.xournalqt.app.QUICK_NOTE`) takes the way of the files above: the activity adds the entry
`xournal-qt:quick-note` to the incoming files, and the native side makes a quick note
([quick-note.md](../features/quick-note.md)) instead of receiving a file, at start and while the app runs. From adb:
`adb shell am start -a org.xournalqt.app.QUICK_NOTE -n org.xournalqt.app/.XournalActivity`. The others are
`NEW_MEMO` and `NEW_TODO`, with the entries `xournal-qt:new-memo` and `xournal-qt:new-todo`.

**Opening and importing through Android's pickers.** "Open…" (tool bar, on a phone "All tools"; Recent), "Import files…" and "Import a
folder…" (library) show Android's system pickers (the Storage Access Framework: `ACTION_OPEN_DOCUMENT` and, for
folders, `ACTION_OPEN_DOCUMENT_TREE`, which Qt's `FileDialog` and `FolderDialog` use on Android). They return
`content://` URIs: "Open…" copies the file into "Opened" as above and opens it; the imports copy into the library's
current folder, a folder with all its subfolders (hidden ones stay behind) and every file the library shows. The
copies go through a staging folder in the app's cache first, in the background ([LibraryModel](../../src/shell/LibraryModel.cpp)
`importUrls`). An image picked for "Insert image" is read the same way.

**Libraries in the phone's storage ("All files access").** A library can be any folder of the shared storage, e.g.
`Documents/Uni`, which a sync app (Syncthing, Syncthing-Fork, FolderSync, Autosync) keeps in step with a computer or
a cloud. The providers' own apps (Nextcloud, OneDrive, Google Drive) only offer `content://` documents, which cannot
be a library; their sync apps mirror into real folders, which can. Such a folder works exactly as on the desktop:
per-folder packs, the search index, and the folder watcher that sees what the sync app changes.
- It needs Android's **"All files access"** (`MANAGE_EXTERNAL_STORAGE`; before Android 11 the storage permission,
  `WRITE_EXTERNAL_STORAGE` with `requestLegacyExternalStorage`). It is asked for only when it is needed: "Open a
  folder as library…" (the library menu ▾), or a library card in Recent or the library menu that lies in the shared
  storage. A dialog explains why ("Allow access to your files?"), Continue opens the system's settings page for the
  app ("Allow access to manage all files"), and when the app comes back with it the step goes on: the folder picker
  opens, or the library that was tapped. Without it a message says that "Import a folder" copies a folder instead.
  (`AppController::openLibrary`, `requestStorageAccess`; the Java side is `XournalActivity.hasAllFilesAccess` and
  `requestAllFilesAccess`.) Google Play allows this permission only to some kinds of apps; fine for sideloading and
  F-Droid, to be revisited for Play.
- **The in-app folder chooser** ([FolderChooser.qml](../../src/app/qml/FolderChooser.qml)): with
  "All files access", "Open a folder as library…" lists the folders itself, from the phone's storage down (tap a
  folder to go in, ↑ to go up), and "Use this folder" opens the one shown. Android's picker refuses the `Download`
  folder, the storage's root and `Android/data` by design; the app can read them by their paths. The storage root
  itself cannot be a library. Without the access, the system's picker below is used (the access is asked for
  first when a folder of the storage is picked).
- Without the in-app chooser the folder is picked with Android's folder picker (Qt's `FolderDialog` is the system's `ACTION_OPEN_DOCUMENT_TREE`
  on Android and gives a `content://` tree URI, no path). A tree of the external storage provider is mapped to its
  path (`ContentFiles::sharedStoragePath`): `content://com.android.externalstorage.documents/tree/primary%3ADocuments%2FUni`
  is `/storage/emulated/0/Documents/Uni`, `home:` is the Documents folder, `<volume id>:` an SD card
  (`/storage/1A2B-3C4D/…`), and the Downloads provider's `downloads` / `raw:<path>` the Download folder. Only when
  the path is there; a folder of another app's provider (a cloud app) gets a message instead. (Android's picker does
  not offer the root of the storage, `Download` itself or `Android/data`.)
- **One window**: Android runs one window, so another library does not start a process of its own as on the
  desktop; the window switches to it (`AppController::switchLibrary`; the open tabs stay). The library is kept in the
  settings (`library` in the `xournalQt` part) and opened at the next start (while the app still has the access). A
  library outside `Xournal_Libraries` is in the Recent grid, as on the desktop, and "New library…" and the libraries
  of the library menu switch the same way. One session journal for all of them (`session.json`).
- The system picker (`content://`) stays for opening and importing single files and for "Import a folder".
- Conflict copies that sync apps leave (Syncthing's `.sync-conflict-…`, "(conflicted copy)", …) are a badge on
  their document's card, with "compare / keep one" (library.md). Android has no trash for files: what is not kept
  is deleted, after a question.
- What a sync app changes is seen as on the desktop: the library's folder watcher shows new and changed files, and
  an open document whose file changes is read again (or, with unsaved changes, the window asks; library.md,
  "Changed by another program").

**Drawing with the finger.** The Fold 7 has no pen, so on Android the finger draws from the first start when the
device reports no stylus (Android's input devices: no `SOURCE_STYLUS`; checked once, at the first start, through
`XournalActivity.hasStylus()`; a tablet with an S Pen starts with it off, as the desktop does). The finger button
in the tool bar (next to the hand; on a phone in "All tools") and Settings → Touch → "Draw with the finger" turn it on and off on every
platform: one finger draws with the current tool, two fingers scroll and zoom (a stroke the first finger began is
taken back), the hand tool still scrolls, and while a pen is near the finger is ignored (palm rejection).

**Going to the background.** Android may end an app in the background without warning (a force stop, swiping it
away in Recents, low memory). When the app leaves the screen (Qt's `ApplicationInactive`, then `ApplicationSuspended`)
the autosave of every document changed since its last autosave is written at once, and the session journal too
(`AppController::applicationStateChanged`); the next start offers them in the recovery dialog. The documents' own
files are not saved then: that is still the user's Save. Autosaves of saved documents are kept in the app's cache on
Android (`cache/xournal-qt/autosaves/`), never next to the document (`.name.autosave.xopp`), where a sync app would
upload them. Autosaving off (Settings) writes nothing.

**What the app keeps privately** (`/data/user/0/org.xournalqt.app/`, `adb shell run-as org.xournalqt.app ls files`):
settings in `files/settings/xournal-qt/`, the resources in `files/share/xournal-qt/` (copied from the APK at start),
`files/fonts.conf` and `files/fonts/` (fonts of your own for text boxes), the recordings in `files/audio/`, caches
in `cache/` (autosaves in `cache/xournal-qt/autosaves/`). Every file: [data-on-disk.md](../architecture/data-on-disk.md). The library cache (covers, search
index) is in `cache/xournal-qt/libraries/` too: on Android a library keeps its cache in the app cache by default, not
in hidden `.xournal_library` folders next to the documents that a sync app would upload ([library.md](../features/library.md),
"Where the cache is kept"; Settings → Storage switches it per library). Android may clear the app cache when storage
runs low; the library then reads its documents once again.

## How it is built

- **Dependencies through vcpkg** ([qt/vcpkg.json](../../vcpkg.json), manifest mode, pinned baseline). Everything is a
  static library (triplet [qt/vcpkg/triplets/arm64-android.cmake](../../vcpkg/triplets/arm64-android.cmake): vcpkg's
  arm64-android, release only, API 28, `c++_shared` like Qt), linked into the one app library
  `libxournal-qt_arm64-v8a.so`. `androiddeployqt` then only has Qt's own libraries to bundle, and nothing can be
  missing at run time (checked: every undefined symbol of the app library resolves in the bundled Qt libraries or the
  system's; only lsan's weak hooks stay open).
- **Toolchains**: Qt's `qt.toolchain.cmake` chains vcpkg's `vcpkg.cmake` (`QT_CHAINLOAD_TOOLCHAIN_FILE`), which
  chains the NDK's `android.toolchain.cmake` (`VCPKG_CHAINLOAD_TOOLCHAIN_FILE`), as QField does.
- **Dependency lookup** ([qt/cmake/XojDeps.cmake](../../cmake/XojDeps.cmake), one target `xoj::deps`): libxml2, libzip
  and qpdf as CMake packages first (vcpkg), pkg-config for the GNOME libraries, which only ship `.pc` files (vcpkg
  installs them). A cross build reads only the target's `.pc` files (`PKG_CONFIG_LIBDIR`). Static builds use
  `pkg-config --static`. The Linux desktop build stays on pkg-config alone, as before (Ubuntu 22.04's libzip CMake
  files are broken and fail even a `QUIET` lookup).
- **Packaging** ([qt/cmake/XqtAndroid.cmake](../../cmake/XqtAndroid.cmake), [qt/packaging/android/](../../packaging/android)):
  Qt's manifest template with the app's id, name and icon (the desktop SVG as PNGs), min SDK 28 (Qt 6.11's minimum),
  target SDK 36, "All files access" (`MANAGE_EXTERNAL_STORAGE`, asked for at run time only when a library in the
  shared storage is opened; the storage permissions up to Android 10), resizable activity, intent filters for "Open
  with" and the share sheet. The APK is debug-signed
  (`QT_ANDROID_DEPLOYMENT_TYPE=Debug`, the SDK's debug keystore) while the native code is `RelWithDebInfo`, so that
  pages draw at full speed.
- **KSyntaxHighlighting** (the colours of code blocks in Markdown): vcpkg's `syntax-highlighting` port builds
  against vcpkg's own Qt and does not support Android, so the script builds KDE's release 6.30.0 itself
  (`ksyntax` step, into `<build>/kf6`): ECM (CMake files), the syntax definition indexer for this machine against the
  desktop Qt (it runs during the build), and the library for Android against the official Qt, static, with the
  definitions inside. Two changes to its sources, made by the script: its resources are compiled without zstd
  (`--no-zstd`; the official Qt for Android cannot read zstd resources), and its command line tool is left out.
  The configure step passes `KF6SyntaxHighlighting_DIR`, so `XqtMarkdown.cmake` finds it as on the desktop.
- **Resources**: page templates, palettes and icons, which the core reads as plain files, are Qt resources in the APK
  and are copied to the app's data folder at start ([AndroidSetup.cpp](../../src/app/AndroidSetup.cpp)).
- **Fonts**: vcpkg's fontconfig knows no configuration on the phone. The app writes its own `fonts.conf` at start
  (`FONTCONFIG_FILE`): `/system/fonts`, `/product/fonts`, the app's `files/fonts`, a cache in the app's cache
  folder, and the generic families mapped to Android's fonts ("Sans" → Roboto, "Serif" → Noto Serif, "Monospace" →
  Droid Sans Mono). The first start scans the system fonts (about 1 MB of cache). Poppler uses its Android font
  backend for PDFs with fonts that are not embedded. It also lists the app's own fonts (`share/xournal-qt/fonts`: the
  colour emoji font, `qt/resources/fonts/README.md`) with the rules that take emoji from it and scale its bitmaps
  (Android has no `conf.d`); the font travels in the APK as a big resource (10.7 MB).
- **Audio recordings** ([audio.md](../features/audio.md), "Android"): Qt Multimedia from aqt (`-m qtmultimedia`; locally the
  Maintenance Tool's "Qt Multimedia" for Android, or `aqt install-qt linux android 6.11.2 android_arm64_v8a -m
  qtmultimedia`), its audio devices only: `qt_import_plugins(xournal-qt EXCLUDE_BY_TYPE multimedia)` keeps its media
  plugins and FFmpeg out of the APK. Without Qt Multimedia the APK builds and offers no recording;
  `XQT_REQUIRE_AUDIO=ON` (the CI) makes that a failure. The microphone permission is asked at the first recording;
  while recording, a foreground service of type microphone (`RecordingService.java`) with a notification (time,
  Pause/Resume, Stop) and a partial wake lock keeps it going with the screen off, and the activity's
  `android.app.background_running` keeps Qt's event loop running in the background.
- **Handwriting search** ([releasing.md](releasing.md#handwriting-onnx-runtime-and-the-model)): `android-build.sh apk`
  fetches ONNX Runtime's AAR from Maven Central (pinned and checked: `qt/packaging/onnxruntime.env`,
  `qt/scripts/onnxruntime-fetch.sh`) and puts its `jni/arm64-v8a/libonnxruntime.so` into
  `qt/packaging/android/libs/arm64-v8a/` and its licence files into `qt/packaging/android/assets/share/doc/xournal-qt/onnxruntime/`
  (both ignored by git). That folder is the package source folder (`QT_ANDROID_PACKAGE_SOURCE_DIR`): androiddeployqt
  copies it and Gradle packs `libs/<abi>/` as native libraries (`lib/arm64-v8a/libonnxruntime.so` in the APK, which
  the app opens by name) and `assets/` as assets. The models travel with the app's other resources. Native libraries
  are stored uncompressed in the APK (Qt's default, no legacy packaging), so the runtime adds its full 33 MB.
- **Folders**: `XDG_CONFIG_HOME`, `XDG_CACHE_HOME`, `XDG_DATA_HOME`, `XDG_STATE_HOME`, `HOME` and `TMPDIR` point to
  the app's own folders before GLib first reads them, so upstream's `Util::getConfigFolder()` and friends work.

## CI build and signing

`.github/workflows/xqt-android.yml` builds the same APK on GitHub Actions: started by hand (Actions → "xournal-qt
Android" → Run workflow) or by a push to the `qt/android-build` branch. It runs `qt/scripts/android-build.sh deps`
and `apk` with Qt 6.11.2 from aqt (with Qt Multimedia, `-m qtmultimedia`), NDK r27c, JDK 17 and vcpkg at the manifest's baseline. The first run builds the C
libraries (an hour or two); they are cached for the next runs. The APK is the artifact `xournal-qt-android-arm64`.
With no device to run it on, the job looks into the APK for the handwriting search instead
(`qt/scripts/hwr-package-check.sh apk`): `lib/arm64-v8a/libonnxruntime.so`, ONNX Runtime's licence files, and every
model file of `qt/resources/hwr/` (as an asset, or by name among the Qt resources of the app's library).

Signing: an update installs over an app only when both are signed with the same key. Without a key in the
repository secrets the CI APK keeps a throwaway debug signature (different on every run). With the secrets
`XQT_ANDROID_KEYSTORE` (the keystore file, base64) and `XQT_ANDROID_KEYSTORE_PASSWORD` (and `XQT_ANDROID_KEY_ALIAS` if
the key's alias is not `xournal-qt`) it is
signed with that release key (`zipalign` + `apksigner`), so every release updates the previous one. The keystore is
never in the repository.

## Left out or changed on Android

| What | Why |
|---|---|
| Tests, the CLI (`xournal-qt-cli`, `xoj-imgdiff`), the golden tests, the spikes | desktop tools (`XQT_BUILD_TESTS/CLI/SPIKES` default OFF on Android) |
| `.deb` packaging (`XqtPackage.cmake`) | replaced by `XqtAndroid.cmake` |
| D-Bus ("Show in file manager") | no Qt D-Bus on Android (already optional); the menu items are hidden, as no intent opens a folder in the Files app reliably |
| Single instance (local socket per library) | Android starts one activity (`singleTop`) |
| A document in a window of its own (a tab dragged off the strip, "Move to a window of its own") | one window (`AdaptiveLayout.mobilePlatform`); tabs are moved about in the strip only |
| Crash handlers (`SessionRecovery::installCrashHandlers`) | they replace the system's handlers, and a crash would leave no backtrace in logcat; to be chained later |
| Lua plugins, X11, gtksourceview | already off in the Qt build |
| Floating point `std::from_chars` | missing in the NDK's libc++; upstream's `g_ascii_strtod` fallback is used (the same check as upstream's CMake) |
| Edge to edge (target SDK 35+): the status bar, the gesture bar and a camera cut-out lie over the window, and the window may not be made smaller for the soft keyboard any more | `main.cpp` reads `QWindow::safeAreaMargins()` into `win.insets` (the controls keep clear, the page is drawn under the bars); the window makes room for the keyboard itself (`win.insets.keyboardTop` from `Qt.inputMethod.keyboardRectangle`, in the screen's pixels) and keeps the text cursor above it (adaptive-layout.md, "Safe areas and the soft keyboard") |

## Checked so far (without the phone)

- `aapt2 dump badging`: `org.xournalqt.app`, version 0.1.0 (100), min SDK 28, target SDK 36, arm64-v8a, debuggable,
  label and icon, the storage permissions above.
- `llvm-readelf`: the app library needs only system libraries and bundled Qt libraries; LOAD segments are aligned to
  16 KB (Android 15+ devices with 16 KB pages).
- A headless x86_64 emulator (Android 15 image, which runs arm64 apps through ARM translation) in
  `build-android/avd` (the author's own AVD is untouched): the app starts in about 7 s (a minute the first time),
  shows the library, creates and saves a document in the default library, draws with the mouse, and renders text
  boxes with Roboto, Noto Serif and Droid Sans Mono (no boxes), umlauts included, and a PDF through poppler. Use
  `-gpu swangle_indirect`: with `swiftshader_indirect` every other triangle of the window is missing.

- The move of the libraries, on the emulator: an APK of the version before with a library in its own folder (PDFs, `.xopp`
  files, a subfolder, "Opened" from "Open with", its cache in the app cache, Recent and a reading position), then
  the new APK over it with `adb install -r`: the offer after the document-mode question, Android's access page, the
  move (all files identical by MD5, times kept, the old folder gone), Recent, the remembered library, the reading
  positions and the library's config and cache folders under the new path; the same with the access given before
  the update and libraries of the same names on the phone ("Default (2)", "Uni (2)"); uninstalled and installed
  again: the libraries in `Documents/Xournal_Libraries` open again after the access; without the access the
  Downloads quick library asks for it, with it the phone's Download folder opens; the in-app folder chooser picks
  `Documents/Uni` and `Download`; no "Show in file manager" in the library menu.

Not checked here: the Fold 7 itself (the [device checklist](../testing/device-checklist.md), "Android"), stylus
input, the Fold's posture changes.
