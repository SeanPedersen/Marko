#!/bin/sh
# Builds and runs the tests that need no window. Usage: model_test.sh SCRATCH_DIR
set -eu
cd "$(dirname "$0")/.."
FTLC=${FTLC:-$(command -v ftlc || echo "$HOME/.ftlc/bin/ftlc")}
mkdir -p "$1"; work=$(mktemp -d "$(realpath "$1")/run.XXXXXX")
export XDG_DATA_HOME="$work/data" XDG_CONFIG_HOME="$work/config" GIT_CONFIG_GLOBAL=/dev/null
"$FTLC" -O1 -g -fsanitize=undefined -w tests/model_test.cpp $(ls src/*.cpp src/platform/posix/*.cpp src/platform/linux/*.cpp | grep -vE '/(main|app[_a-z]*|view[_a-z]*|wayland|keymap|canvas|icons|font|font_files|layout|theme|print_layout|print_dialog|pdf)\.cpp$') third_party/md4c/md4c.c -o "$1/model_test"
"$1/model_test" "$work" 2>&1 | tee "$1/model_test.log"
! grep -q '^FAIL\|runtime error' "$1/model_test.log"
