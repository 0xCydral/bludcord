#!/bin/sh
# Builds bludcord-sticker: ./build.sh OUTDIR. ThorVG is fetched once and linked in.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
[ $# -ge 1 ] || { echo "usage: $0 OUTDIR" >&2; exit 1; }
out=$(cd "$1" && pwd)

URL=https://github.com/thorvg/thorvg/releases/download/v1.1.4/thorvg-1.1.4.tar.xz
SUM=b448d88a005173e56d668d7baa08925b65569589226f73f2146775b0f796ce6c
third=$here/third_party
sums() { if command -v sha256sum >/dev/null; then sha256sum -c - >/dev/null 2>&1; else shasum -a 256 -c - >/dev/null 2>&1; fi; }
src=$third/thorvg-1.1.4
lib=$third/build/src/libthorvg-1.a

if [ ! -f "$lib" ]; then
    for t in meson ninja; do command -v $t >/dev/null || { echo "bludcord-sticker needs $t to be built" >&2; exit 1; }; done
    mkdir -p "$third"
    if ! echo "$SUM  $third/thorvg.tar.xz" | sums; then
        echo "fetching ThorVG"
        curl -fsSL --proto '=https' --proto-redir '=https' -o "$third/thorvg.part" "$URL"
        echo "$SUM  $third/thorvg.part" | sums || { echo "ThorVG: wrong checksum" >&2; exit 1; }
        mv "$third/thorvg.part" "$third/thorvg.tar.xz"
    fi
    rm -rf "$third/build" "$src"
    tar -xJf "$third/thorvg.tar.xz" -C "$third"
    # Only the player: no files, no scripts inside of stickers, no threads.
    meson setup "$third/build" "$src" --buildtype=release -Ddefault_library=static -Db_ndebug=true -Dloaders=lottie \
        -Dbindings=capi -Dthreads=false -Dfile=false -Dextra= -Dpartial=false > "$third/build.log" 2>&1 &&
        ninja -C "$third/build" >> "$third/build.log" 2>&1 || { tail -20 "$third/build.log" >&2; exit 1; }
fi

if [ ! -f "$out/bludcord-sticker" ] || [ -n "$(find "$here/sticker.c" "$here/build.sh" "$lib" -newer "$out/bludcord-sticker" -print -quit)" ]; then
    case $(uname -s) in
        Linux) hard="-fPIE" tight="-s -pie -Wl,--gc-sections -Wl,-z,relro,-z,now" ;;
        *) hard="" tight="-Wl,-dead_strip" ;;
    esac
    ${CC:-cc} -std=gnu17 -Wall -Wextra -O2 -D_FORTIFY_SOURCE=3 -fstack-protector-strong $hard -DTVG_STATIC \
        -isystem "$src/src/bindings/capi" -c "$here/sticker.c" -o "$third/sticker.o"
    ${CXX:-c++} $tight "$third/sticker.o" "$lib" -lm -o "$out/.bludcord-sticker.new"
    mv -f "$out/.bludcord-sticker.new" "$out/bludcord-sticker"
fi
