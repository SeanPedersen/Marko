#!/bin/sh
# Runs a window test inside a private headless labwc session; the user's desktop is not touched.
# Usage: window_test.sh OUTPUT_DIR [window_test.py|edit_window_test.py]
set -eu
mkdir -p "$1"
out=$(realpath "$1"); here=$(dirname "$(realpath "$0")")
export XDG_RUNTIME_DIR="$out/run" XDG_CONFIG_HOME="$out/config" XDG_STATE_HOME="$out/state" XDG_DATA_HOME="$out/data" WLR_BACKENDS=headless WLR_RENDERER=pixman
rm -rf "$out/state" "$out/data"; mkdir -p "$XDG_RUNTIME_DIR" "$XDG_CONFIG_HOME/labwc"; chmod 700 "$XDG_RUNTIME_DIR"
unset WAYLAND_DISPLAY DISPLAY DBUS_SESSION_BUS_ADDRESS
labwc -C "$XDG_CONFIG_HOME/labwc" >"$out/labwc.log" 2>&1 &
compositor=$!
trap 'kill $compositor' EXIT
sleep 1
WAYLAND_DISPLAY=$(basename "$(ls -d "$XDG_RUNTIME_DIR"/wayland-? | head -1)"); export WAYLAND_DISPLAY
PYTHONDONTWRITEBYTECODE=1 timeout 60 python3 "$here/${2:-window_test.py}" "$out"
