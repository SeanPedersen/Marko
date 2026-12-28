#!/bin/sh
# Builds the editing tests with undefined-behaviour checks and runs them; each FILE also gets random edits, in parallel.
# Usage: edit_test.sh SCRATCH_DIR [FILE...]
set -eu
cd "$(dirname "$0")/.."
FTLC=${FTLC:-$(command -v ftlc || echo "$HOME/.ftlc/bin/ftlc")}
out=$1; shift; mkdir -p "$out"
"$FTLC" -O1 -g -fsanitize=undefined -w tests/edit_test.cpp $(ls src/*.cpp src/platform/posix/files.cpp | grep -E '/(files|paths|editor|source_edit|row_style|line_prefix|file_store|text|document|markdown|math|math_(array|box|delimiter|macros|parse|stretch|tables)|chemistry|pattern|highlight|images)\.cpp$') third_party/md4c/md4c.c -o "$out/edit_test"
i=0
for file in "$@"; do
    for seed in 1 51 101; do
        i=$((i + 1)); mkdir -p "$out/$i"
        FIRST_SEED=$seed timeout 60 "$out/edit_test" "$out/$i" "$file" >"$out/$i.log" 2>&1 &
    done
done
[ "$i" -gt 0 ] || { i=1; mkdir -p "$out/1"; timeout 60 "$out/edit_test" "$out/1" >"$out/1.log" 2>&1 & }
wait
status=0
for n in $(seq "$i"); do tail -n 1 "$out/$n.log"; grep -qa '^FAIL\|runtime error' "$out/$n.log" && { status=1; grep -aA12 -E '^FAIL|runtime error' "$out/$n.log" | head -${LINES_SHOWN:-40}; }; done
exit $status
