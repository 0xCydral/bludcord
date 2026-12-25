#!/bin/sh
# Builds Krew on Ubuntu 24.04 for other distributions, and packs it: dist/krew-VERSION-linux-x86_64.tar.gz.
# What is not on every desktop is linked in, from linux-libs.sh; linux-packages.sh has the rest of what it takes.
set -eu
cd "$(dirname "$0")/../.."
libs=$PWD/.libs/out
version=$(sed -n 's/^pub const VERSION: str = "\(.*\)"/\1/p' apps/krew/errands/wire.blood)
export BLOOD_CC="${BLOOD_CC:-clang-20}"
PKG_CONFIG_PATH="$libs/lib/pkgconfig" LIBRARY_PATH="$libs/lib" PATH="$libs/bin:$PATH" ./build.sh
for f in krew krew-av krew-sticker libdave.so; do [ -f "build/$f" ] || { echo "$f was not built" >&2; exit 1; }; done
rm -rf dist/krew && mkdir -p dist/krew
cp -R build/krew build/krew-av build/krew-sticker build/libdave.so build/krew.png build/install.sh build/fonts build/licenses dist/krew/
cp "$libs"/licenses/* dist/krew/licenses/

# Only what a desktop has anyway may be asked of it.
usual='^(libc|libm|libstdc\+\+|libgcc_s|ld-linux-x86-64|libdave|libwayland-client|libxkbcommon|libxcb|libxcb-randr|libfreetype|libharfbuzz|libfontconfig|libdbus-1|libpulse|libpipewire-0\.3|libsystemd|libdl|libpthread|librt)\.so'
for f in krew krew-av krew-sticker libdave.so; do
    more=$(readelf -d "dist/krew/$f" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p' | grep -Ev "$usual" || true)
    [ -z "$more" ] || { echo "$f also needs: $more" >&2; exit 1; }
    echo "$f: glibc $(readelf -V "dist/krew/$f" | grep -o 'GLIBC_[0-9.]*' | sort -uV | tail -1)"
done
tar -C dist --owner=0 --group=0 -czf "dist/krew-$version-linux-x86_64.tar.gz" krew
