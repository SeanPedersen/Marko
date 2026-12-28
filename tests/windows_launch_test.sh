#!/bin/bash
# Calls of marko.exe from a terminal: they return, and share one window. Usage: windows_launch_test.sh OUTPUT_DIR [EXECUTABLE], see wine_session.sh
set -u
cd "$(dirname "$0")/.."
. tests/wine_session.sh

sleep 60 | wine cmd >/dev/null 2>&1 & # otherwise the first call would also start Wine itself, which keeps the streams open
sleep 2
printf 'three\n' >"$notes/third.md"
running() { [ "$(for process in /proc/[0-9]*; do tr '\0' '\n' <"$process/cmdline" 2>/dev/null | head -1; done | grep -c 'marko\.exe$')" -eq 1 ]; }
tabs_are() { [ "$(tr -d '\r' <"$session/session" | sed -n 's/^tab\t.*\///p' | tr '\n' ' ')" = "$1" ]; }
returns() { # the pipe stays open as long as any process holds it; Wine itself never lets go of the error stream
    local what=$1 begin=$SECONDS; shift
    if set -o pipefail; timeout 20 wine "$program" "$@" 2>>"$out/marko.log" | cat && [ $((SECONDS - begin)) -lt 10 ]; then echo "ok   $what"; else echo "FAIL $what"; failed=1; fi
}
returns "the first call returns" 'C:\marko-test\other.md'
check "and leaves a window" is_shown
returns "the second call returns" 'C:\marko-test\Über.md'
check "its file gets a new tab" tabs_are 'other.md Über.md '
(cd "$notes/sub" && returns "a relative path" '..\third.md'; exit $failed) || failed=1
check "is that of the caller" tabs_are 'other.md Über.md third.md '
check "in one process" running
xdotool windowminimize "$(window)" 2>/dev/null; returns "a call without a file" ; check "shows the window" is_shown
for name in a b c d; do printf 'x\n' >"$notes/$name.md"; wine "$program" "C:\\marko-test\\$name.md" >>"$out/marko.log" 2>&1 & calls="${calls:-} $!"; done
wait $calls; has_all() { for name in a b c d; do grep -q "/$name.md" "$session/session" || return 1; done; }
check "many calls at once lose no file" has_all
check "and still share one process" running
magick import -window root "$out/shared.png"
exit $failed
