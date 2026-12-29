#!/usr/bin/env bash
# Smoke test of the portable Windows folder, in MSYS2 (the CI runs it after windows-deploy.sh, see
# qt/docs/development/windows.md):
#
#   qt/scripts/windows-smoke.sh <program folder> <output folder>
#
# The CLI and the app run with a PATH of Windows alone: a DLL missing from the folder fails here, not on the user's
# machine. Everything they print goes to <output folder>/<step>.log, with the files they wrote next to it.
#   1. xournal-qt-cli --version
#   2. exports that tell apart what fails: strokes to PNG (raster, no text), text to PDF (text, no raster), text to
#      PNG (both), images to PDF, a PDF background to PDF (poppler, qpdf)
#   3. text-probe (qt/tools/text-probe.c): Pango and Cairo alone, drawing text into a PNG and a PDF, with the DLLs of
#      the folder; with Pango's default backend on Windows (win32, which died drawing into images on 2026-09-24),
#      with and without the UTF-8 C locale, and with fontconfig
#   4. the app off-screen: opens a library and a document, saves a screenshot of its window after 5 s, quits; then
#      a library given as a Windows path with backslashes
#   5. recording (qt/docs/features/audio.md, "Platforms"): Qt6Multimedia.dll is in the folder and Qt's FFmpeg media
#      plugin and FFmpeg's DLLs are not; `xournal-qt --audio-info` says "recording: available" (the runner has no
#      microphone: the devices it lists are for information)
#   6. handwriting (qt/docs/development/releasing.md, "Handwriting"): onnxruntime.dll and the Visual C++ runtime DLLs it
#      imports are in bin/, every model of qt/resources/hwr/ is in share/xournal-qt/hwr-models/ (hwr-package-check.sh),
#      and `xournal-qt --hwr-info` finds the runtime and the models and reads its sample (exit code 0)
#   7. Typst: xqt_rust.dll is in bin/, and `xournal-qt --typst-info` makes a document with it
#
# When a step fails (not when it hangs), it runs again under gdb, which stops at the crash, abort() or exit() and
# prints the backtraces and the loaded DLLs into <step>.gdb.log. A failing text export also runs with FC_DEBUG=1 and
# G_MESSAGES_DEBUG=all and without the UTF-8 C locale (XQT_NO_UTF8_LOCALE=1); a failing app with Qt's plugin and QML
# import traces, without the UTF-8 C locale, and without a document. The text export with Pango's win32 backend
# (XQT_WIN_PANGO_WIN32=1) always runs, for information. Only the steps of 1, 2, 4, 5, 6 and 7 count as failures.
#
# Exit codes as MSYS2 reports them for Windows programs: 139 an access violation (SIGSEGV), 127 any other fatal
# NTSTATUS (stack overflow, heap corruption, __fastfail from abort() or an invalid C runtime parameter) or a DLL that
# cannot be loaded, 124 the time ran out.
set -uo pipefail

if [[ $# -ne 2 ]]; then
    echo "usage: $0 <program folder> <output folder>" >&2
    exit 2
fi
dist=$(cd "$1" && pwd)
mkdir -p "$2"
out=$(cd "$2" && pwd)
source_dir=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
fixtures="$source_dir/test/files"
bin="$dist/bin"
windows=$(cygpath -u "${SYSTEMROOT:-C:\\Windows}")
clean_path="$windows/System32:$windows:$windows/System32/Wbem"
# Arguments are given as Windows paths (cygpath -m); MSYS2 must not rewrite them.
export MSYS2_ARG_CONV_EXCL='*'
win() { cygpath -m "$1"; }

failures=0
gdb_runs=0
max_gdb_runs=8

# debug <step> [VAR=value ...] <program> <arguments...>: the same again under gdb (with MSYS2's PATH for gdb itself;
# the program still loads its DLLs from its own folder first).
debug() {
    local step=$1
    shift
    local envs=()
    while [[ $# -gt 0 && $1 =~ ^[A-Za-z_][A-Za-z0-9_]*= ]]; do
        envs+=("$1")
        shift
    done
    if ! command -v gdb > /dev/null; then
        echo "::warning::no gdb (mingw-w64-ucrt-x86_64-gdb) for a backtrace of $step"
        return
    fi
    if ((gdb_runs >= max_gdb_runs)); then
        echo "=== $step: no gdb run (already $gdb_runs)"
        return
    fi
    gdb_runs=$((gdb_runs + 1))
    printf '\n=== %s under gdb (%s)\n' "$step" "$(cygpath -w "$1")"
    /usr/bin/timeout --kill-after=10 300 /usr/bin/env "${envs[@]}" gdb -q -batch -nx \
        -ex 'set pagination off' -ex 'set width 0' -ex 'set print thread-events off' -ex 'set debuginfod enabled off' \
        -ex 'set breakpoint pending on' -ex 'break abort' -ex 'break exit' -ex 'break _exit' \
        -ex 'run' \
        -ex 'echo \n--- backtrace (innermost 60)\n' -ex 'bt 60' \
        -ex 'echo \n--- backtrace (outermost 15)\n' -ex 'bt -15' \
        -ex 'echo \n--- registers\n' -ex 'info registers rip rsp' \
        -ex 'echo \n--- all threads\n' -ex 'thread apply all bt 15' \
        -ex 'echo \n--- DLLs\n' -ex 'info sharedlibrary' \
        --args "$(cygpath -w "$1")" "${@:2}" > "$out/$step.gdb.log" 2>&1
    cat "$out/$step.gdb.log"
}

# attempt <step> <seconds> [VAR=value ...] <program> <arguments...>: runs it with a PATH of Windows alone; on
# failure once more under gdb. Returns the exit code.
attempt() {
    local step=$1 seconds=$2
    shift 2
    printf '\n=== %s: %s\n' "$step" "$*"
    local rc=0
    PATH="$clean_path" /usr/bin/timeout --kill-after=10 "$seconds" /usr/bin/env "$@" > "$out/$step.log" 2>&1 || rc=$?
    cat "$out/$step.log"
    if ((rc == 124 || rc == 137)); then
        echo "::error::$step: still running after $seconds s (killed)"
    elif ((rc != 0)); then
        echo "::error::$step: exit code $rc (see $step.log)"
        debug "$step" "$@"
    else
        echo "=== $step: ok"
    fi
    return $rc
}

# variant <step> <seconds> [VAR=value ...] <program> <arguments...>: a diagnostic run, no gdb, not counted.
variant() {
    local step=$1 seconds=$2
    shift 2
    printf '\n=== %s (diagnostic): %s\n' "$step" "$*"
    local rc=0
    PATH="$clean_path" /usr/bin/timeout --kill-after=10 "$seconds" /usr/bin/env "$@" > "$out/$step.log" 2>&1 || rc=$?
    tail -n 200 "$out/$step.log"
    echo "=== $step: exit code $rc"
}

# expect_file <step> <file>: the step wrote a file that is not empty
expect_file() {
    if [[ -s "$2" ]]; then
        echo "=== $1: wrote $(basename "$2") ($(stat -c %s "$2") bytes)"
    else
        echo "::error::$1: $(basename "$2") was not written"
        failures=$((failures + 1))
    fi
}

library="$out/library"
mkdir -p "$library"
cp "$fixtures/load/text-fileversion-5.xopp" "$fixtures/load/image-fileversion-5.xopp" "$fixtures/load/strokes.xopp" \
    "$library/"
cp "$fixtures/packaged_xopp/pdfBackground/old.xopp" "$fixtures/packaged_xopp/pdfBackground/old.xopp.bg.pdf" "$library/"

# Settings and caches of these runs stay in the output folder.
export XDG_CONFIG_HOME XDG_CACHE_HOME XDG_DATA_HOME
XDG_CONFIG_HOME=$(win "$out/config")
XDG_CACHE_HOME=$(win "$out/cache")
XDG_DATA_HOME=$(win "$out/data")
fontconfig_env=(PANGOCAIRO_BACKEND=fc "FONTCONFIG_PATH=$(win "$dist/etc/fonts")")

# --- The CLI -------------------------------------------------------------------------------------------------------
cli="$bin/xournal-qt-cli.exe"
text="$(win "$library/text-fileversion-5.xopp")"
attempt cli-version 60 "$cli" --version || failures=$((failures + 1))
attempt cli-strokes-png 120 "$cli" "$(win "$library/strokes.xopp")" \
    "--create-img=$(win "$out/strokes.png")" --export-png-dpi=72 || failures=$((failures + 1))
ls "$out"/strokes*.png > /dev/null 2>&1 || { echo "::error::cli-strokes-png: no PNG written"; failures=$((failures + 1)); }
attempt cli-text-pdf 120 "$cli" "$text" "--create-pdf=$(win "$out/text.pdf")" || failures=$((failures + 1))
expect_file cli-text-pdf "$out/text.pdf"
if ! attempt cli-text-png 300 "$cli" "$text" "--create-img=$(win "$out/text.png")" --export-png-dpi=72; then
    failures=$((failures + 1))
    variant cli-text-png-debug 300 FC_DEBUG=1 G_MESSAGES_DEBUG=all "$cli" "$text" \
        "--create-img=$(win "$out/text-debug.png")" --export-png-dpi=72
    variant cli-text-png-no-utf8 300 XQT_NO_UTF8_LOCALE=1 "$cli" "$text" \
        "--create-img=$(win "$out/text-no-utf8.png")" --export-png-dpi=72
fi
# Pango's own Windows backend, which died drawing text into images (2026-09-24): does it still?
variant cli-text-png-win32 120 XQT_WIN_PANGO_WIN32=1 "$cli" "$text" "--create-img=$(win "$out/win32.png")" \
    --export-png-dpi=72
if ls "$out"/win32*.png > /dev/null 2>&1; then
    echo "::notice::Pango's win32 font backend drew text into a PNG this time (XQT_WIN_PANGO_WIN32=1); see windows.md"
fi
ls "$out"/text*.png > /dev/null 2>&1 || { echo "::error::cli-text-png: no PNG written"; failures=$((failures + 1)); }
attempt cli-image-pdf 120 "$cli" "$(win "$library/image-fileversion-5.xopp")" \
    "--create-pdf=$(win "$out/image.pdf")" || failures=$((failures + 1))
expect_file cli-image-pdf "$out/image.pdf"
attempt cli-pdf-background 120 "$cli" "$(win "$library/old.xopp")" \
    "--create-pdf=$(win "$out/old.pdf")" || failures=$((failures + 1))
expect_file cli-pdf-background "$out/old.pdf"

# --- Pango and Cairo alone -----------------------------------------------------------------------------------------
# Built here with MSYS2's compiler, run with the DLLs of the folder (as the app loads them).
probe="$bin/text-probe.exe"
if command -v gcc > /dev/null && pkg-config --exists pangocairo cairo-pdf; then
    printf '\n=== building text-probe\n'
    # shellcheck disable=SC2046  # pkg-config's flags are words
    if gcc -O1 -g "$source_dir/qt/tools/text-probe.c" $(pkg-config --cflags --libs pangocairo cairo-pdf) -o "$probe" \
        > "$out/text-probe-build.log" 2>&1; then
        probe_run() {  # probe_run <step> [VAR=value ...] [utf8]
            local step=$1
            shift
            local envs=() args=()
            for a in "$@"; do
                if [[ $a == *=* ]]; then envs+=("$a"); else args+=("$a"); fi
            done
            printf '\n=== %s (diagnostic)\n' "$step"
            local rc=0
            PATH="$bin:$clean_path" /usr/bin/timeout --kill-after=10 300 /usr/bin/env "${envs[@]}" "$probe" \
                "$(win "$out/$step")" "${args[@]}" > "$out/$step.log" 2>&1 || rc=$?
            cat "$out/$step.log"
            echo "=== $step: exit code $rc"
            if ((rc != 0 && rc != 124 && rc != 137)); then
                debug "$step" "${envs[@]}" "$probe" "$(win "$out/$step-gdb")" "${args[@]}"
            fi
        }
        # Pango's default on Windows is its win32 backend: these two show whether it still dies (under gdb, where).
        probe_run probe-default
        probe_run probe-default-utf8 utf8
        probe_run probe-fontconfig "${fontconfig_env[@]}"
    else
        cat "$out/text-probe-build.log"
        echo "::warning::text-probe did not build (text-probe-build.log)"
    fi
    rm -f "$probe"  # (the folder has been published already; keep it as it was)
else
    echo "::warning::no gcc or no pkg-config for pangocairo: text-probe skipped"
fi

# --- The app -------------------------------------------------------------------------------------------------------
# Off-screen, Qt Quick's software renderer (no GPU on the runner), log to stderr (a GUI program's messages go to the
# debugger otherwise).
# XQT_LOG_INPUT: the input log's code runs once on Windows (no input comes off-screen).
app_env=(QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software QT_FORCE_STDERR_LOGGING=1 XQT_SCREENSHOT_DELAY_MS=5000
    XQT_LOG_INPUT=1)
app_args=("$bin/xournal-qt.exe" "$(win "$library")" "$text")
if ! attempt app 300 "${app_env[@]}" "XQT_SCREENSHOT=$(win "$out/app.png")" "${app_args[@]}"; then
    failures=$((failures + 1))
    # Again, with Qt saying which plugins it looks for and why they do not load.
    variant app-plugins 180 "${app_env[@]}" "XQT_SCREENSHOT=$(win "$out/app-plugins.png")" QT_DEBUG_PLUGINS=1 \
        QML_IMPORT_TRACE=1 "${app_args[@]}"
    variant app-no-utf8 180 "${app_env[@]}" "XQT_SCREENSHOT=$(win "$out/app-no-utf8.png")" XQT_NO_UTF8_LOCALE=1 \
        "${app_args[@]}"
    # The library alone, no document: is it the document's page (text) or the window itself?
    variant app-no-document 180 "${app_env[@]}" "XQT_SCREENSHOT=$(win "$out/app-no-document.png")" \
        "$bin/xournal-qt.exe" "$(win "$library")"
fi
expect_file app "$out/app.png"

# A library given as a Windows path with backslashes, as Explorer and the library menu (Downloads, 2026-09-24:
# "cannot open c//") hand it over.
downloads="$out/Downloads"
mkdir -p "$downloads"
cp "$fixtures/load/strokes.xopp" "$downloads/"
attempt app-windows-path 300 "${app_env[@]}" "XQT_SCREENSHOT=$(win "$out/app-windows-path.png")" \
    "$bin/xournal-qt.exe" "$(cygpath -w "$downloads")" || failures=$((failures + 1))
expect_file app-windows-path "$out/app-windows-path.png"

# --- Recording -------------------------------------------------------------------------------------------------------
printf '\n=== recording: what the folder has\n'
if [[ -f "$bin/Qt6Multimedia.dll" ]]; then
    echo "Qt6Multimedia.dll: $(stat -c %s "$bin/Qt6Multimedia.dll") bytes; it imports:"
    objdump -p "$bin/Qt6Multimedia.dll" 2> /dev/null | tr -d '\r' | sed -n 's/^[[:space:]]*DLL Name: /  /p'
else
    echo "::error::recording: no Qt6Multimedia.dll in bin/ (the build has no Qt Multimedia, or the deploy left it out)"
    failures=$((failures + 1))
fi
# Audio in and out need no media plugin (qt/docs/features/audio.md): the FFmpeg plugin and FFmpeg's DLLs stay out
ffmpeg=$(find "$bin" -maxdepth 2 \( -ipath '*/multimedia/*' -o -iname 'avcodec-*.dll' -o -iname 'avformat-*.dll' \
    -o -iname 'avutil-*.dll' -o -iname 'swresample-*.dll' \) | sort)
if [[ -n "$ffmpeg" ]]; then
    echo "::error::recording: media plugins or FFmpeg DLLs in the folder, which audio does not need:"
    echo "$ffmpeg"
    failures=$((failures + 1))
fi
if attempt audio-info 60 QT_QPA_PLATFORM=offscreen QT_FORCE_STDERR_LOGGING=1 "$bin/xournal-qt.exe" --audio-info; then
    grep -q '^recording: available (Qt Multimedia' "$out/audio-info.log" ||
        { echo "::error::audio-info: recording is not available through Qt Multimedia"; failures=$((failures + 1)); }
else
    failures=$((failures + 1))
fi

# --- Handwriting ------------------------------------------------------------------------------------------------------
# ONNX Runtime next to the program, with the Visual C++ runtime it imports (the runner has that in System32, so the
# clean PATH alone would not notice it missing), the models file for file, and `xournal-qt --hwr-info`: exit code 1
# when the runtime or a model is missing or the built-in sample is not read (qt/docs/development/releasing.md)
printf '\n=== handwriting: what the folder has\n'
if [[ -f "$bin/onnxruntime.dll" ]]; then
    echo "onnxruntime.dll: $(stat -c %s "$bin/onnxruntime.dll") bytes"
    while IFS= read -r dll; do
        case "${dll,,}" in
            msvcp140*.dll | vcruntime140*.dll | concrt140.dll)
                if [[ -f "$bin/$dll" ]]; then
                    echo "  $dll: in bin/"
                else
                    echo "::error::handwriting: onnxruntime.dll imports $dll, which is not in bin/"
                    failures=$((failures + 1))
                fi
                ;;
        esac
    done < <(objdump -p "$bin/onnxruntime.dll" 2> /dev/null | tr -d '\r' | sed -n 's/^[[:space:]]*DLL Name: //p')
else
    echo "::error::handwriting: no onnxruntime.dll in bin/"
    failures=$((failures + 1))
fi
bash "$source_dir/qt/scripts/hwr-package-check.sh" models "$dist/share/xournal-qt" || failures=$((failures + 1))
if attempt hwr-info 120 QT_QPA_PLATFORM=offscreen QT_FORCE_STDERR_LOGGING=1 "$bin/xournal-qt.exe" --hwr-info; then
    grep -qi 'onnxruntime' "$out/hwr-info.log" || echo "::warning::hwr-info: the output does not name ONNX Runtime"
else
    failures=$((failures + 1))
fi

# --- Typst ------------------------------------------------------------------------------------------------------------
# The Rust library is there, and `xournal-qt --typst-info` makes a document with it (exit code 1 when not)
printf '\n=== Typst: what the folder has\n'
if [[ -f "$bin/xqt_rust.dll" ]]; then
    echo "xqt_rust.dll: $(stat -c %s "$bin/xqt_rust.dll") bytes"
else
    echo "::error::Typst: no xqt_rust.dll in bin/"
    failures=$((failures + 1))
fi
attempt typst-info 120 QT_QPA_PLATFORM=offscreen QT_FORCE_STDERR_LOGGING=1 "$bin/xournal-qt.exe" --typst-info || failures=$((failures + 1))

printf '\n=== %d failure(s)\n' "$failures"
((failures == 0))
