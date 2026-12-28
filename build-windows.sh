#!/bin/sh
# Builds marko.exe for 64-bit Windows with MinGW-w64: on Linux as a cross-compiler, on Windows in an MSYS2 UCRT64 shell. See build-windows.ps1 for PowerShell.
# Extra arguments go to the compiler, e.g. ./build-windows.sh -O0 -g      CROSS=prefix- chooses another toolchain.
set -eu
cd "$(dirname "$0")"
if [ -z "${CROSS+set}" ]; then
    CROSS=
    for prefix in x86_64-w64-mingw32ucrt- x86_64-w64-mingw32-; do
        if command -v "${prefix}g++" >/dev/null; then CROSS=$prefix; break; fi
    done
fi
case $(uname -s)$CROSS in Linux) echo "build-windows.sh: no MinGW-w64 found; install mingw-w64-gcc (Arch) or g++-mingw-w64-x86-64 (Debian)" >&2; exit 1 ;; esac

out=build/windows; rm -rf "$out"; mkdir -p "$out"
export CROSS out
"${CROSS}windres" -I packaging/windows packaging/windows/marko.rc "$out/resources.o"
printf '%s\n' third_party/md4c/md4c.c src/*.cpp src/platform/windows/*.cpp | xargs -P "$(nproc)" -I '{}' sh -c '
    source=$1; shift
    object=$out/$(echo "$source" | tr / _).o
    case $source in *.c) compiler=gcc standard=gnu17 ;; *) compiler=g++ standard=c++23 ;; esac
    exec "$CROSS$compiler" -std=$standard -O2 -ffunction-sections -fdata-sections "$@" -c "$source" -o "$object"' sh '{}' "$@"
"${CROSS}g++" "$out"/*.o -static -mwindows -s -Wl,--gc-sections -ldwmapi -lole32 -lshell32 -luuid -o marko.exe
echo "Built marko.exe"
