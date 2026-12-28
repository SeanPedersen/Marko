#!/bin/sh
# Builds and runs windows_test.cpp from the objects that build-windows.sh left; on Linux this needs wine and WINEPREFIX.
set -eu
cd "$(dirname "$0")/.."
CROSS=${CROSS-x86_64-w64-mingw32ucrt-}; out=build/windows; run=; [ "$(uname -s)" != Linux ] || run=wine
modules=$(for object in "$out"/*.o; do case $object in */src_main.cpp.o | */src_app* | */src_view* | */src_platform_windows_window.cpp.o) ;; *) echo "$object" ;; esac; done)
"${CROSS}g++" -std=c++23 -O1 -Wall tests/windows_test.cpp $modules -static -lole32 -lshell32 -luuid -o "$out/windows_test.exe"
work=$(mktemp -d "${WINEPREFIX:-/tmp}/${WINEPREFIX:+drive_c/}marko-XXXXXX"); trap 'rm -rf "$work"' EXIT
if [ -n "$run" ]; then target="C:\\$(basename "$work")"; else target=$(cygpath -w "$work"); fi
$run "$out/windows_test.exe" "$target"
