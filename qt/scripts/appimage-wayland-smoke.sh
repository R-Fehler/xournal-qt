#!/usr/bin/env bash
# xournal-qt: starts the AppImage (or the program) on a Wayland desktop of its own (weston, without a screen and without
# X11) and looks whether it comes up there by itself and draws its window.
#
#   qt/scripts/appimage-wayland-smoke.sh xournal-qt-x86_64.AppImage [folder for the picture and the logs]
#
# Needs weston and Mesa's software OpenGL (weston, libgl1-mesa-dri, libegl1). The app gets a home folder of its own.
set -euo pipefail

app="$(realpath "$1")"
out="${2:-wayland-smoke}"
mkdir -p "$out"
out="$(realpath "$out")"
work="$(mktemp -d)"
weston_pid=
trap '[ -z "$weston_pid" ] || kill "$weston_pid" 2>/dev/null || true; rm -rf "$work"' EXIT
mkdir -m 700 "$work/run" "$work/home"
export XDG_RUNTIME_DIR="$work/run" LIBGL_ALWAYS_SOFTWARE=1

# (--use-gl: windows drawn with OpenGL, as on a real desktop)
weston --backend=headless-backend.so --use-gl --width=1280 --height=900 --socket=xqt-smoke --idle-time=0 \
    > "$out/weston.log" 2>&1 &
weston_pid=$!
for _ in $(seq 50); do [ -S "$XDG_RUNTIME_DIR/xqt-smoke" ] && break; sleep 0.2; done
[ -S "$XDG_RUNTIME_DIR/xqt-smoke" ] || { cat "$out/weston.log"; echo "error: weston did not start"; exit 1; }

# As in a Wayland session: nothing chooses the platform, and there is no X11 to fall back to
rm -f "$out/window.png"
status=0
env -u DISPLAY -u QT_QPA_PLATFORM -u QT_QUICK_BACKEND HOME="$work/home" XDG_SESSION_TYPE=wayland \
    WAYLAND_DISPLAY=xqt-smoke WAYLAND_DEBUG=1 APPIMAGE_EXTRACT_AND_RUN=1 \
    XQT_SCREENSHOT="$out/window.png" XQT_SCREENSHOT_DELAY_MS=5000 \
    timeout 120 "$app" > "$out/app.log" 2>&1 || status=$?

fail() {
    grep -v '^\[[ 0-9.]*\]' "$out/app.log" | tail -40  # (without the protocol's lines)
    echo "error: $1"
    exit 1
}
[ "$status" = 0 ] || fail "the app ended with $status"
grep -q 'set_app_id("xournal-qt")' "$out/app.log" || fail "no Wayland window was opened"
[ -s "$out/window.png" ] || fail "no picture of the window"
echo "Wayland: the window came up, $(stat -c %s "$out/window.png") bytes of picture"
