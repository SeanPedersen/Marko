#!/bin/bash
# Drives marko.exe under Wine on a virtual screen. Needs wine, Xvfb, openbox, xdotool, xclip and ImageMagick; see build-windows.sh.
# Usage: windows_window_test.sh OUTPUT_DIR [EXECUTABLE]      Uses the Wine prefix in WINEPREFIX, so do not point that at one you care about.
set -u
cd "$(dirname "$0")/.."
out=$(realpath -m "$1"); program=${2:-marko.exe}; mkdir -p "$out"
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

wine "$program" 'C:\marko-test\Über.md' >"$out/marko.log" 2>&1 &
check "window opens" is_shown
sleep .8; xdotool windowfocus "$(window)" mousemove 700 420 click 1; sleep .2
keys ctrl+Home End; xdotool type --delay 30 ' two'
check "typing is saved" has '# One two'
keys ctrl+z ctrl+z ctrl+z ctrl+z ctrl+s
check "undo" has_not two
keys ctrl+End shift+Home ctrl+c
check "copy to other programs" clipboard_is 'alpha beta'
printf 'grün\n日本' | xclip -i -selection clipboard; keys End; sleep .3; keys ctrl+v ctrl+s
check "paste from other programs" has '日本'
check "umlauts survive" has 'grün'
keys ctrl+a; keys ctrl+shift+b ctrl+s
check "shortcut with shift" has '**'
keys ctrl+z ctrl+s; sleep .5
printf '# Changed outside\n' >"$note"; sleep 1.2; keys ctrl+End; xdotool type --delay 30 'more'
check "changes from outside are loaded" has 'outside'
check "and can be edited" has 'more'
magick import -window root "$out/window.png"

before=$(xdotool getwindowgeometry "$(window)" | awk '/Geometry/{print $2}')
eval "$(xdotool getwindowgeometry --shell "$(window)")"
xdotool mousemove $((X + WIDTH - 2)) $((Y + HEIGHT - 2)) mousedown 1; sleep .3
for step in 40 80 120 160; do xdotool mousemove $((X + WIDTH - 2 - step)) $((Y + HEIGHT - 2 - step)); sleep .1; done
xdotool mouseup 1
check "resizing at the edge" size_is != "$before"
sleep .5; magick import -window root "$out/resized.png"
eval "$(xdotool getwindowgeometry --shell "$(window)")"; small=${WIDTH}x$HEIGHT
xdotool mousemove $((X + WIDTH - 50)) $((Y + 20)) click 1
check "maximize button" size_is != "$small"
sleep .5; magick import -window root "$out/maximized.png"
eval "$(xdotool getwindowgeometry --shell "$(window)")"
xdotool mousemove $((X + WIDTH - 50)) $((Y + 20)) click 1
check "and back" size_is = "$small"
check "title" title_has 'Über'
keys ctrl+q
check "quits" is_gone
check "session is saved" grep -q 'Changed\|ber.md' "$WINEPREFIX"/drive_c/users/*/AppData/Local/marko/session
wine "$program" 'C:\marko-test' >>"$out/marko.log" 2>&1 &
check "opens a folder" is_shown
sleep .8; xdotool windowclose "$(window)" 2>/dev/null
timeout 10 wine "$program" --wrong 2>&1 | grep -q 'usage' && echo "ok   usage" || { echo "FAIL usage"; failed=1; }
exit $failed
