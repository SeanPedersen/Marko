#!/bin/sh
# Builds ./marko, a static executable. Extra arguments go to ftlc, e.g. ./build.sh -O0 -g
set -eu
cd "$(dirname "$0")"
FTLC=${FTLC:-$(command -v ftlc || echo "$HOME/.ftlc/bin/ftlc")}
exec "$FTLC" -O2 "$@" src/*.cpp src/platform/posix/*.cpp src/platform/linux/*.cpp third_party/md4c/md4c.c -o marko
