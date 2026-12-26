#!/bin/sh
# Builds ./marko, a static executable. Extra arguments go to ftlc, e.g. ./build.sh -O0 -g
set -eu
cd "$(dirname "$0")"
FTLC=${FTLC:-$(command -v ftlc || echo "$HOME/.ftlc/bin/ftlc")}
# -Wno-discarded-qualifiers: ftlc reports a false positive in md4c.c when it is compiled together with the C++ files (https://github.com/rysana-os/ftlc/issues/82)
exec "$FTLC" -O2 -Wno-discarded-qualifiers "$@" src/*.cpp src/platform/posix/*.cpp src/platform/linux/*.cpp third_party/md4c/md4c.c -o marko
