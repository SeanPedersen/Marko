# What the window tests under Wine share: a virtual screen, a folder of notes and ways to look at the window. Sourced with OUTPUT_DIR [EXECUTABLE].
# Needs wine, Xvfb, openbox, xdotool, xclip and ImageMagick; see build-windows.sh. Uses the Wine prefix in WINEPREFIX, so do not point that at one you care about.
out=$(realpath -m "$1"); program=$(realpath "${2:-marko.exe}"); mkdir -p "$out"
: "${WINEPREFIX:?set WINEPREFIX to a Wine prefix for tests}"
export LC_ALL=C.UTF-8 WINEDEBUG=-all DISPLAY=:${TEST_DISPLAY:-93}
notes=$WINEPREFIX/drive_c/marko-test; note=$notes/Über.md; failed=0
session=$(echo "$WINEPREFIX"/drive_c/users/*/AppData/Local/marko); rm -rf "$notes" "$session"; mkdir -p "$notes/sub"
printf '# One\n\nalpha beta\n' >"$note"; printf 'x\n' >"$notes/other.md"
Xvfb "$DISPLAY" -screen 0 1400x900x24 >/dev/null 2>&1 & screen=$!
trap 'wineserver -k; kill $screen' EXIT
sleep .5; openbox >/dev/null 2>&1 &
wait_for() { for _ in $(seq 50); do "$@" >/dev/null 2>&1 && return 0; sleep .1; done; return 1; }
check() { local what=$1; shift; if wait_for "$@"; then echo "ok   $what"; else echo "FAIL $what"; failed=1; magick import -window root "$out/$(echo "$what" | tr ' ' _).png"; fi; }
window() { xdotool search --onlyvisible --name 'marko$' | head -1; }
is_shown() { [ -n "$(window)" ]; }
is_gone() { ! is_shown; }
has() { grep -qF -- "$1" "$note"; }
has_not() { ! has "$1"; }
size_is() { [ "$(xdotool getwindowgeometry "$(window)" | awk '/Geometry/{print $2}')" "$1" "$2" ]; }
clipboard_is() { [ "$(timeout 2 xclip -o -selection clipboard | tr -d '\r')" = "$1" ]; }
title_has() { xdotool getwindowname "$(window)" | grep -qF -- "$1"; }
keys() { xdotool key --delay 40 "$@"; sleep .15; }

