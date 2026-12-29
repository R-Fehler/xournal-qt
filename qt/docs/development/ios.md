# iPad and iPhone

There is no iOS app yet. This is what was found out on 2026-12-29, and the plan. **Checked** = read in Qt's, vcpkg's or
our source, in the documentation, or tried in the CI; **likely** = concluded from it.

**In short:** it looks feasible, and the Android build has solved much of it already. A Mac is not needed to begin:
GitHub's Macs build it and run it in the simulator. Two things decide it: whether the C libraries (glib, pango,
poppler) build for iOS, which `xqt-ios.yml` tries, and whether a library made of real folders works in iOS's sandbox.
The App Store has a licence problem (below); installing on your own iPad does not.

## What is known

### Qt
- Qt 6.11.2 for iOS is free to download (`aqt install-qt mac ios 6.11.2 ios`), Qt Multimedia with it. It needs
  [iOS 17 and Xcode 15](https://doc.qt.io/qt-6.11/ios.html). Checked.
- It is **static** ([QTBUG-42937](https://qt-project.atlassian.net/browse/QTBUG-42937)): QML modules and plugins are
  linked into the app. New here: on Android Qt's libraries are shared. Checked.
- Its **simulator libraries are for x86_64 only**; Apple Silicon runs them through Rosetta. So the simulator build uses the
  triplet `x64-ios`. Qt 6.12 has an arm64 simulator too, but needs iOS 18, and aqtinstall 3.3.0 does not know its layout
  yet. Checked.
- `QAudioSource` is reported not to record on iOS since Qt 6.9
  ([QTBUG-148543](https://qt-project.atlassian.net/browse/QTBUG-148543)): recordings may have to wait.

### The C libraries
- The same `qt/vcpkg.json` as Android, with triplets of ours ([qt/vcpkg/triplets](../../vcpkg/triplets)): iOS 17, static,
  release only. vcpkg's own iOS triplets are not tested by vcpkg. The ports with autotools need to be told that they are
  built for another system (`VCPKG_MAKE_BUILD_TRIPLET`), else they try to run what they built
  ([vcpkg#52351](https://github.com/microsoft/vcpkg/issues/52351)). Poppler gets its `fontconfig` feature. Checked.
- Whether they all build is not known yet: `xqt-ios.yml` tries it, but on 2026-12-29 GitHub had no free Mac for it. The
  Typst library did build, for the simulator.
- As on Android: static pkg-config flags (`XQT_STATIC_DEPS` in `XojDeps.cmake`), a `fonts.conf` of our own, and
  KSyntaxHighlighting built by us. Likely.

### Typst and handwriting
- iOS takes no loose `.dylib` ([TN2435](https://developer.apple.com/library/archive/technotes/tn2435/_index.html)). The
  Rust library is built as a static one (`qt/scripts/rust-build.sh --target aarch64-apple-ios`; the CI builds it), and
  `TypstLibrary.cpp` needs a branch that takes its functions from the program itself instead of opening a file.
- ONNX Runtime 1.30.0, the version we use, has a static build for iOS (the pod `onnxruntime-c`): `OrtRuntime.cpp` needs the
  same.
- The memory a Typst document may take (512 MB to 2 GB) must be lower: iOS ends an app that takes too much.

### Apple Pencil
Qt gives pressure, tilt, hover and all the samples between two frames
([quiview.mm](https://github.com/qt/qtbase/blob/v6.11.2/src/plugins/platforms/ios/quiview.mm)), which is what the canvas
works with. Checked. Missing are the double tap, the squeeze, and Apple's predicted points; the samples of one frame
share a time, which the stabiliser and the pressure taken from the speed see. Three ways:

| Way | Gains | Costs (estimated) |
| --- | --- | --- |
| **Qt alone: begin with this** | works with our canvas, all tools, `.xopp` | nearly nothing |
| A small piece of UIKit beside it that feeds `CanvasInput` | double tap, squeeze, prediction, exact times | 1–2 weeks; double tap and squeeze alone 1–2 days ([UIPencilInteraction](https://developer.apple.com/documentation/uikit/uipencilinteraction)) |
| Apple's canvas (`PKCanvasView`) | Apple's ink and its latency | a month or more: it owns input, drawing and scrolling, so our tools and strokes would have to be converted |

### Files
- **Simple, first:** the libraries are in the app's own Documents folder, which the Files app shows
  (`UIFileSharingEnabled`, `LSSupportsOpeningDocumentsInPlace`). `Library.cpp` asks Qt for that folder already.
- **Folders elsewhere** (iCloud Drive, Nextcloud): the user chooses one, and the app keeps the permission
  ([Apple](https://developer.apple.com/documentation/uikit/providing-access-to-directories)). Our core opens files by
  their path (`std::filesystem`, libzip, poppler), so the app has to hold that permission as long as the library is open.
  Files that iCloud has not downloaded yet, and noticing changes, have to be tried.
- `QProcess` (printing) and `std::system` (`src/util/Util.cpp`) do not exist on iOS. Likely.

### The licence and the App Store
Facts, not legal advice. The app is under the GPL, with the copyright of all Xournal++ contributors.
- The Free Software Foundation holds that the App Store's terms are
  [further restrictions, which the GPL forbids](https://www.fsf.org/blogs/licensing/more-about-the-app-store-gpl-enforcement).
  VLC was [taken down in 2011](https://9to5mac.com/2011/01/07/vlc-for-ios-removed-from-the-app-store/) after one of its
  contributors complained.
- Other GPL apps are there today ([QField](https://apps.apple.com/us/app/qfield-for-qgis/id1531726814),
  [Saber](https://github.com/saber-notes/saber)). That shows that it is tolerated, not that it is allowed.
- An exception would need the consent of every Xournal++ contributor, and of poppler's. Any one of them could have the app
  taken down.
- Source code and an unsigned `.ipa` to install oneself do not go through Apple's store.

## On a Mac: begin here
The author has a Mac mini (M1). It is much quicker than the CI: a build takes minutes, and an iPad on its cable gets the app
from Xcode. Nothing of the app's code has been changed for iOS yet; this is what reading it showed.

**To install** (about 60 GB free; not tried yet):
```sh
xcode-select --install                       # and Xcode itself from the App Store, started once, with its iOS platform
softwareupdate --install-rosetta             # Qt 6.11's simulator libraries are for Intel
brew install cmake ninja ccache pkgconf autoconf autoconf-archive automake libtool bison gperf aqtinstall
aqt install-qt mac ios 6.11.2 ios -m qtmultimedia -O ~/Qt
aqt install-qt mac desktop 6.11.2 clang_64 -m qtmultimedia -O ~/Qt   # the tools of the build (QT_HOST_PATH)
```
An Apple Silicon simulator without Rosetta support does not start an Intel app; Xcode 26 may offer the simulator's "universal"
variant for that. The iPad itself is arm64 and does not have this problem, so it is the better first target if it is at hand.

**Then, in this order:**
1. **The C libraries**: the commands of `xqt-ios.yml` (vcpkg at the baseline, `--triplet=arm64-ios` for the iPad,
   `x64-ios` for the simulator, `--host-triplet=arm64-osx-release`).
2. **A script `qt/scripts/ios-build.sh`** after the model of `android-build.sh`: `deps`, `ksyntax`, `app`.
3. **CMake**: iOS wherever `CMakeLists.txt` asks for `ANDROID` (app only, no tests and CLI); `XQT_STATIC_DEPS` on in
   `XojDeps.cmake`; a `XqtIos.cmake` with an `Info.plist` of our own (microphone, Files app, document types).
4. **The app's files** (templates, icons, fonts, models) go into the `.app` as files, and `XQT_RESOURCE_DIR` points there.
   Android's way, Qt resources copied at the start, does not carry over: Qt has no `BIG_RESOURCES` for iOS with Xcode.
5. **`main.cpp`**: what `AndroidSetup.cpp` does (the folders of GLib, a `fonts.conf`, here with `/System/Library/Fonts`), one
   window, one instance, and `FileOpenFilter`, which is macOS only today.

**Places that need a branch for iOS:**

| Place | Why |
| --- | --- |
| `SystemApps.cpp`, `PdfPrinting.cpp`, `AppController.cpp` | `QProcess` is not in Qt for iOS (checked: the feature is off). `QPrinter` and its dialogs are there |
| `src/util/Util.cpp` | `std::system` does not exist in the iOS SDK; an upstream file: leave it out of the build or replace it (ADR 0002) |
| `TypstLibrary.cpp`, `OrtRuntime.cpp` | they open a library file; linked in statically instead. Both may be off at first |
| `SystemApps::canShowInFileManager`, `canTrash` | as on Android: no |
| `XojDeps.cmake` | `APPLE` is also true for iOS: `libintl` comes from vcpkg, not from Homebrew |
| `SessionRecovery.cpp`, `AudioControl.cpp`, `Library.cpp`, `AppContext.cpp`, `PathUtil.cpp` | decide by macOS or Android today; `Q_OS_MACOS` is not set on iOS, `__APPLE__` is |

**Pictures of the app:** `xcrun simctl io booted screenshot page.png`. The same in the CI is step 2 of the plan.

## Without a Mac
- **Building and the simulator:** GitHub's Macs, free for a public repository. The simulator has no Pencil.
- **On an iPad:** the CI makes an unsigned `.ipa`, and a tool on Linux signs it with an Apple ID and installs it (such as
  [iloader](https://github.com/nab138/iloader); not tried). With a **free Apple ID** an app runs
  [7 days](https://developer.apple.com/support/compare-memberships/), then it is installed again. With the paid
  membership (99 $ a year) it runs a year, and TestFlight and the store are possible.
- **A Mac** is only really needed for debugging and measuring on the iPad in comfort.

## Plan
| Step | Size (estimated) |
| --- | --- |
| 0. The C libraries build in the CI (`xqt-ios.yml`) | 1–3 days |
| 1. The app compiles and links: static QML, what differs on iOS, without Typst and handwriting | 1–2 weeks |
| 2. It starts in the simulator; pictures of it from the CI | 2–4 days |
| 3. An unsigned `.ipa` on the iPad: the Pencil, the memory | 2–5 days |
| 4. Files: the Documents folder, open and share, then folders elsewhere | 1–3 weeks |
| 5. Typst and handwriting, linked in | 3–5 days |
| 6. Double tap and squeeze, recording, polish | 1–3 weeks |

After step 3 it is known whether writing feels right, before the larger part of the work.

**To decide:** is installing it oneself good enough for the beginning? Which iPad and Pencil is it tried on? Qt 6.11
(iOS 17), or 6.12 once it can be fetched (iOS 18, better Pencil support)?
