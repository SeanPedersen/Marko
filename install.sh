#!/bin/sh
# Builds marko and installs it with its icon and menu entry, for the current user unless PREFIX says otherwise.
# Usage: ./install.sh [--uninstall]      for all users: ./build.sh && sudo PREFIX=/usr/local ./install.sh
set -eu
cd "$(dirname "$0")"
PREFIX=${PREFIX:-$HOME/.local}
case $PREFIX in /*) ;; *) echo "install.sh: PREFIX must be an absolute path" >&2; exit 2 ;; esac
binary=$PREFIX/bin/marko
entry=$PREFIX/share/applications/marko.desktop
icons=$PREFIX/share/icons/hicolor
icon=$icons/scalable/apps/marko.svg

# Menus and file managers read these caches; each tool is optional.
refresh_caches() {
    if command -v update-desktop-database >/dev/null; then update-desktop-database -q "$PREFIX/share/applications" || true; fi
    if [ -f "$icons/icon-theme.cache" ] && command -v gtk-update-icon-cache >/dev/null; then gtk-update-icon-cache -q -t -f "$icons" || true; fi
}

case ${1:-} in
    '') ;;
    --uninstall)
        rm -f "$binary" "$entry" "$icon"
        refresh_caches
        echo "Removed marko from $PREFIX. Settings stay in ~/.local/state/marko."
        exit ;;
    *) echo "usage: [PREFIX=/usr/local] ./install.sh [--uninstall]" >&2; exit 2 ;;
esac

# Under sudo ftlc is usually not found; an executable that was built before is used then.
if command -v "${FTLC:-ftlc}" >/dev/null || [ -x "$HOME/.ftlc/bin/ftlc" ]; then
    ./build.sh -w
elif [ ! -x marko ]; then
    echo "install.sh: ftlc is needed to build marko, see README.md" >&2
    exit 1
fi

install -Dm755 marko "$binary"
install -Dm644 packaging/marko.svg "$icon"
install -d "$(dirname "$entry")"
sed "s|^Exec=marko|Exec=\"$binary\"|" packaging/marko.desktop >"$entry" # menus may not have PREFIX/bin on their PATH
chmod 644 "$entry"
refresh_caches

echo "Installed $binary"
case :$PATH: in *":$PREFIX/bin:"*) ;; *) echo "Add $PREFIX/bin to your PATH to start it as \"marko\"." ;; esac
