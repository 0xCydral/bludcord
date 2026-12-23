#!/bin/sh
# Links bludcord, where it lies beside this, into ~/.local/bin and adds it to the desktop's menu.
# `install.sh --remove` takes both away again.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
entry="${XDG_DATA_HOME:-$HOME/.local/share}/applications/bludcord.desktop"
link=$HOME/.local/bin/bludcord
if [ "${1:-}" = --remove ]; then
    rm -f "$entry"
    [ ! -L "$link" ] || rm -f "$link"
    exit 0
fi
mkdir -p "$(dirname "$link")" "$(dirname "$entry")"
ln -sfn "$here/bludcord" "$link"
printf '[Desktop Entry]\nType=Application\nName=bludcord\nComment=A Discord client\nExec="%s"\nIcon=%s\nCategories=Network;InstantMessaging;\nStartupWMClass=bludcord\n' "$here/bludcord" "$here/bludcord.png" > "$entry"
echo "linked ~/.local/bin/bludcord and added it to the menu"
