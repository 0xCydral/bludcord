#!/bin/sh
# Builds bludcord-av: ./build.sh OUTDIR [asan]
# Leaves OUTDIR/bludcord-av and OUTDIR/libdave.so, which belong side by side.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
[ $# -ge 1 ] || { echo "usage: $0 OUTDIR [asan]" >&2; exit 1; }
mkdir -p "$1"
out=$(cd "$1" && pwd)
kind=${2:-plain}

DAVE_URL=https://github.com/discord/libdave/releases/download/v1.3.0/cpp/libdave-Linux-X64-boringssl.zip
DAVE_SUM=096e2b4cb64f4c9a5551b954ff717a89db7c5fe94e901860c339dd98d6f2c15d
third=$here/third_party
dave=$third/libdave

if [ ! -f "$dave/lib/libdave.so" ]; then
    mkdir -p "$third"
    zip=$third/libdave.zip
    if ! echo "$DAVE_SUM  $zip" | sha256sum -c --status 2>/dev/null; then
        echo "fetching libdave"
        curl -fsSL --proto '=https' --proto-redir '=https' -o "$zip.part" "$DAVE_URL"
        echo "$DAVE_SUM  $zip.part" | sha256sum -c --status || { echo "libdave: wrong checksum" >&2; exit 1; }
        mv "$zip.part" "$zip"
    fi
    mkdir -p "$dave"
    if command -v bsdtar >/dev/null; then bsdtar -xf "$zip" -C "$dave"
    elif command -v unzip >/dev/null; then unzip -qo "$zip" -d "$dave"
    else python3 -I -m zipfile -e "$zip" "$dave"; fi
fi

need="opus libpulse libpipewire-0.3 libavformat libavcodec libswscale libswresample libavutil libsodium libcrypto libcurl libsystemd webrtc-audio-processing-1 rnnoise"
missing=
for p in $need; do pkg-config --exists "$p" 2>/dev/null || missing="$missing $p"; done
if [ -n "$missing" ]; then
    echo "bludcord-av needs these libraries (with their headers):$missing" >&2
    exit 1
fi
curl-config --protocols 2>/dev/null | grep -qx WSS || { echo "bludcord-av needs a libcurl with WebSockets (wss)" >&2; exit 1; }

CXX=${CXX:-c++}
flags="-std=c++20 -Wall -Wextra -Wno-missing-field-initializers -fno-plt -pthread"
if [ "$kind" = asan ]; then flags="$flags -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer"
else flags="$flags -O2 -D_FORTIFY_SOURCE=3 -fstack-protector-strong -D_GLIBCXX_ASSERTIONS"; fi
# System headers of others are not ours to warn about.
inc="-isystem $dave/include $(pkg-config --cflags $need | tr ' ' '\n' | grep -vxE -e '-I/usr/include/?' | sed 's/^-I/-isystem /' | tr '\n' ' ')"
libs=$(pkg-config --libs $need)

obj=$here/.build/$kind
mkdir -p "$obj"
stamp="$CXX $flags $inc"
anew=
[ "$(cat "$obj/flags" 2>/dev/null)" = "$stamp" ] || { anew=1; echo "$stamp" > "$obj/flags"; }

pids=
objects=
for src in "$here"/src/*.cpp; do
    o=$obj/$(basename "$src" .cpp).o
    objects="$objects $o"
    # Compiled anew when the source or any header is newer.
    if [ -z "$anew" ] && [ -f "$o" ] && [ -z "$(find "$src" "$here"/src/*.hpp -newer "$o" -print -quit)" ]; then continue; fi
    ($CXX $flags $inc -c "$src" -o "$o.$$" && mv "$o.$$" "$o") &
    pids="$pids $!"
done
bad=0
for p in $pids; do wait "$p" || bad=1; done
if [ $bad != 0 ]; then echo again > "$obj/flags"; exit 1; fi

strip=
[ "$kind" = asan ] || strip=-s
$CXX $flags $strip $objects -o "$out/bludcord-av.$$" "$dave/lib/libdave.so" $libs \
    -Wl,--as-needed -Wl,-z,relro -Wl,-rpath,'$ORIGIN'
cp -f "$dave/lib/libdave.so" "$out/libdave.so.$$"
mv -f "$out/libdave.so.$$" "$out/libdave.so"
mv -f "$out/bludcord-av.$$" "$out/bludcord-av"
