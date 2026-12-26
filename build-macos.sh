#!/bin/sh
# Builds build/marko.app on macOS 13 or later. Needs Apple's command line tools (xcode-select --install), version 16 or later for C++23.
# Usage: ./build-macos.sh [--install] [FLAG...]      --install copies it to /Applications; other arguments go to the compiler, e.g. -O0 -g
# UNIVERSAL=1 builds for Intel and Apple silicon. SIGN="Developer ID Application: ..." signs for distribution; otherwise it only runs on this Mac.
set -eu
cd "$(dirname "$0")"
[ "$(uname -s)" = Darwin ] || { echo "build-macos.sh: this has to run on a Mac, because Apple's frameworks are only there" >&2; exit 1; }
xcrun --find clang++ >/dev/null 2>&1 || { echo "build-macos.sh: install the command line tools with: xcode-select --install" >&2; exit 1; }
install=; if [ "${1:-}" = --install ]; then install=1; shift; fi

out=build/macos; rm -rf "$out"; mkdir -p "$out"
architectures=; if [ -n "${UNIVERSAL:-}" ]; then architectures="-arch arm64 -arch x86_64"; fi
common="$architectures -mmacosx-version-min=13.0"
export out common
# xcrun finds Apple's compiler even when another one, such as Homebrew's, comes first on the PATH.
printf '%s\n' third_party/md4c/md4c.c src/*.cpp src/platform/posix/*.cpp src/platform/macos/*.cpp src/platform/macos/*.mm | xargs -P "$(sysctl -n hw.ncpu)" -I '{}' sh -c '
    source=$1; shift
    object=$out/$(echo "$source" | tr / _).o
    case $source in *.c) compiler="xcrun clang -std=gnu17" ;; *.mm) compiler="xcrun clang++ -std=c++23 -fobjc-arc" ;; *) compiler="xcrun clang++ -std=c++23" ;; esac
    exec $compiler $common -O2 "$@" -c "$source" -o "$object"' sh '{}' "$@"

app=build/marko.app; rm -rf "$app"; mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
xcrun clang++ $common "$out"/*.o -Wl,-dead_strip -framework Cocoa -framework QuartzCore -framework IOSurface -framework PDFKit -framework CoreServices -o "$app/Contents/MacOS/marko"
cp packaging/macos/Info.plist "$app/Contents/Info.plist"
cp packaging/macos/marko.icns "$app/Contents/Resources/marko.icns"
if [ -n "${SIGN:-}" ]; then codesign --force --options runtime --timestamp --sign "$SIGN" "$app"; else codesign --force --sign - "$app"; fi
echo "Built $app; start it with: open $app      or: $app/Contents/MacOS/marko FILE"

[ -n "$install" ] || exit 0
target=/Applications/marko.app
rm -rf "$target"; cp -R "$app" "$target"
echo "Installed $target"
