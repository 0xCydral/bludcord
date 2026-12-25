#!/bin/sh
# Links Krew, where it lies beside this, into ~/.local/bin and adds it to the desktop's menu.
# `install.sh --remove` takes both away again.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
entry="${XDG_DATA_HOME:-$HOME/.local/share}/applications/krew.desktop"
link=$HOME/.local/bin/krew
if [ "${1:-}" = --remove ]; then
    rm -f "$entry"
    [ ! -L "$link" ] || rm -f "$link"
    exit 0
fi
mkdir -p "$(dirname "$link")" "$(dirname "$entry")"
ln -sfn "$here/krew" "$link"
printf '[Desktop Entry]\nType=Application\nName=krew\nComment=A Discord client\nExec="%s"\nIcon=%s\nCategories=Network;InstantMessaging;\nStartupWMClass=krew\n' "$here/krew" "$here/krew.png" > "$entry"
echo "linked ~/.local/bin/krew and added it to the menu"
