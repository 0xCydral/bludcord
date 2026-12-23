#!/bin/sh
# Builds bludcord on Ubuntu 24.04 for other distributions, and packs it: dist/bludcord-VERSION-linux-x86_64.tar.gz.
# What is not on every desktop is linked in, from linux-libs.sh; linux-packages.sh has the rest of what it takes.
set -eu
cd "$(dirname "$0")/../.."
libs=$PWD/.libs/out
version=$(sed -n 's/^pub const VERSION: str = "\(.*\)"/\1/p' apps/bludcord/errands/wire.blood)
export BLOOD_CC="${BLOOD_CC:-clang-20}"
PKG_CONFIG_PATH="$libs/lib/pkgconfig" LIBRARY_PATH="$libs/lib" PATH="$libs/bin:$PATH" ./build.sh
for f in bludcord bludcord-av bludcord-sticker libdave.so; do [ -f "build/$f" ] || { echo "$f was not built" >&2; exit 1; }; done
rm -rf dist/bludcord && mkdir -p dist/bludcord
cp -R build/bludcord build/bludcord-av build/bludcord-sticker build/libdave.so build/bludcord.png build/install.sh build/fonts build/licenses dist/bludcord/
cp "$libs"/licenses/* dist/bludcord/licenses/

# Only what a desktop has anyway may be asked of it.
usual='^(libc|libm|libstdc\+\+|libgcc_s|ld-linux-x86-64|libdave|libwayland-client|libxkbcommon|libxcb|libxcb-randr|libfreetype|libharfbuzz|libfontconfig|libdbus-1|libpulse|libpipewire-0\.3|libsystemd|libdl|libpthread|librt)\.so'
for f in bludcord bludcord-av bludcord-sticker libdave.so; do
    more=$(readelf -d "dist/bludcord/$f" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p' | grep -Ev "$usual" || true)
    [ -z "$more" ] || { echo "$f also needs: $more" >&2; exit 1; }
    echo "$f: glibc $(readelf -V "dist/bludcord/$f" | grep -o 'GLIBC_[0-9.]*' | sort -uV | tail -1)"
done
tar -C dist --owner=0 --group=0 -czf "dist/bludcord-$version-linux-x86_64.tar.gz" bludcord
