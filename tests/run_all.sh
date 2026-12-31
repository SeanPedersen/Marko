#!/bin/sh
# Runs every test in parallel. Output goes to build/tests. The window tests need labwc, xkbcli, wl-clipboard, git and python3.
set -u
cd "$(dirname "$0")/.."
FTLC=${FTLC:-$(command -v ftlc || echo "$HOME/.ftlc/bin/ftlc")}
out=build/tests; mkdir -p "$out"
./build.sh || exit 1
{ "$FTLC" tests/keymap_test.cpp src/platform/linux/keymap.cpp -o "$out/keymap_test" && "$out/keymap_test" <tests/keymap_numeric.txt; echo "exit $?"; } >"$out/keymap.log" 2>&1 &
{ tests/model_test.sh "$out/model"; echo "exit $?"; } >"$out/model.log" 2>&1 &
{ tests/edit_test.sh "$out/edit" README.md tests/math.md; echo "exit $?"; } >"$out/edit.log" 2>&1 &
{ tests/window_test.sh "$out/reader"; echo "exit $?"; } >"$out/reader.log" 2>&1 &
{ tests/window_test.sh "$out/folder" folder_window_test.py; echo "exit $?"; } >"$out/folder.log" 2>&1 &
{ tests/window_test.sh "$out/menus" menu_window_test.py; echo "exit $?"; } >"$out/menus.log" 2>&1 &
{ "$FTLC" -O1 -g -fsanitize=undefined tests/kanban_test.cpp src/kanban.cpp src/line_prefix.cpp -o "$out/kanban_test" && "$out/kanban_test"; echo "exit $?"; } >"$out/kanban.log" 2>&1 &
{ "$FTLC" -O1 -g -fsanitize=undefined tests/math_test.cpp $(ls src/math*.cpp | grep -v math_fonts) src/chemistry.cpp src/pattern.cpp src/text.cpp -o "$out/math_test" && "$out/math_test" <tests/math_reference.txt; echo "exit $?"; } >"$out/math.log" 2>&1 &
{ "$FTLC" -O1 -g -fsanitize=undefined tests/chemistry_test.cpp src/chemistry.cpp src/pattern.cpp src/text.cpp -o "$out/chemistry_test" && "$out/chemistry_test" <tests/chemistry_reference.txt; echo "exit $?"; } >"$out/chemistry.log" 2>&1 &
{ tests/window_test.sh "$out/board" board_window_test.py; echo "exit $?"; } >"$out/board.log" 2>&1 &
{ tests/window_test.sh "$out/boardfile" board_file_window_test.py; echo "exit $?"; } >"$out/boardfile.log" 2>&1 &
{ tests/window_test.sh "$out/pins" pin_window_test.py; echo "exit $?"; } >"$out/pins.log" 2>&1 &
{ tests/window_test.sh "$out/links" link_window_test.py; echo "exit $?"; } >"$out/links.log" 2>&1 &
{ tests/window_test.sh "$out/notes" note_link_window_test.py; echo "exit $?"; } >"$out/notes.log" 2>&1 &
{ tests/window_test.sh "$out/clicks" click_window_test.py; echo "exit $?"; } >"$out/clicks.log" 2>&1 &
{ tests/window_test.sh "$out/textkeys" text_keys_window_test.py; echo "exit $?"; } >"$out/textkeys.log" 2>&1 &
{ tests/window_test.sh "$out/print" print_window_test.py; echo "exit $?"; } >"$out/print.log" 2>&1 &
{ tests/window_test.sh "$out/toolbar" toolbar_window_test.py; echo "exit $?"; } >"$out/toolbar.log" 2>&1 &
{ tests/window_test.sh "$out/textmenu" text_menu_window_test.py; echo "exit $?"; } >"$out/textmenu.log" 2>&1 &
{ tests/window_test.sh "$out/formula" formula_window_test.py; echo "exit $?"; } >"$out/formula.log" 2>&1 &
{ tests/window_test.sh "$out/changes" change_window_test.py; echo "exit $?"; } >"$out/changes.log" 2>&1 &
{ tests/window_test.sh "$out/size" window_size_test.py; echo "exit $?"; } >"$out/size.log" 2>&1 &
{ tests/window_test.sh "$out/launch" launch_window_test.py; echo "exit $?"; } >"$out/launch.log" 2>&1 &
{ tests/window_test.sh "$out/editor" edit_window_test.py; echo "exit $?"; } >"$out/editor.log" 2>&1 &
wait
status=0
for name in keymap model kanban math chemistry edit reader editor folder menus board boardfile pins links notes clicks textkeys textmenu toolbar print size formula launch changes; do
    if grep -qax 'exit 0' "$out/$name.log"; then echo "ok   $name"; else echo "FAIL $name, see $out/$name.log"; status=1; fi
done
exit $status
