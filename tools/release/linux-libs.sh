#!/bin/sh
# Builds what bludcord-av needs and distributions have in a dozen different versions, or not at all, into
# .libs/out, to be linked in: FFmpeg with no more than is played here, dav1d, OpenH264, curl with WebSockets,
# RNNoise and WebRTC's audio processing. For the release; who builds for themselves uses what is installed.
set -eu
cd "$(dirname "$0")/../.."
top=$PWD/.libs
out=$top/out
jobs=$(nproc)
[ ! -f "$out/whole" ] || exit 0
rm -rf "$top/src" "$out"
mkdir -p "$top/src" "$top/got" "$out/lib/pkgconfig" "$out/licenses"
export PKG_CONFIG_PATH="$out/lib/pkgconfig" PATH="$out/bin:$PATH" CFLAGS="-O2 -fPIC" CXXFLAGS="-O2 -fPIC"

# take NAME SUM URL LICENCE: unpacked into src/NAME.
take() {
    file=$top/got/$1.tar
    if ! echo "$2  $file" | sha256sum -c --status 2>/dev/null; then
        curl -fsSL --retry 3 --proto '=https' --proto-redir '=https' -o "$file" "$3"
        echo "$2  $file" | sha256sum -c --status || { echo "$1: wrong checksum" >&2; exit 1; }
    fi
    mkdir "$top/src/$1"
    tar --no-same-owner -xf "$file" -C "$top/src/$1" --strip-components=1
    cp "$top/src/$1/$4" "$out/licenses/$1"
}
# quiet NAME COMMAND...: what it says is shown only when it fails.
quiet() {
    log=$top/$1.log; shift
    "$@" >> "$log" 2>&1 || { tail -40 "$log" >&2; exit 1; }
}
# Libraries that are linked in bring their own needs along.
open_up() {
    for pc in "$out"/lib/pkgconfig/*.pc; do
        sed -i -e 's/^Requires\.private:/Requires:/' -e 's/^Libs\.private:/Libs:/' "$pc"
        for key in Requires Libs; do
            [ "$(grep -c "^$key:" "$pc")" -lt 2 ] || { all=$(sed -n "s/^$key: *//p" "$pc" | tr '\n' ' '); sed -i "/^$key:/d" "$pc"; echo "$key: $all" >> "$pc"; }
        done
    done
}

echo "dav1d"
take dav1d 76ad07ab121d68407b64a6f50f540c90ca0b066d178bdc9adbea14acf4ce25a9 https://code.videolan.org/videolan/dav1d/-/archive/1.5.5/dav1d-1.5.5.tar.gz COPYING
(cd "$top/src/dav1d" && quiet dav1d meson setup b --prefix="$out" --libdir=lib --buildtype=release -Ddefault_library=static -Denable_tools=false -Denable_tests=false && quiet dav1d ninja -C b install)

echo "OpenH264"
take openh264 5178775c8b440073e70920e97d195efff721c0e56d0a78cc82c919e95d54924d https://github.com/cisco/openh264/archive/refs/tags/v2.7.0.tar.gz LICENSE
(cd "$top/src/openh264" && quiet openh264 make -j"$jobs" PREFIX="$out" install-static)

echo "FFmpeg"
take ffmpeg 1a4d394ae63d190a526cd052eb4415c156b5c5e2df37efab41a7de0b8fde2433 https://ffmpeg.org/releases/ffmpeg-9.1.tar.xz COPYING.LGPLv2.1
(cd "$top/src/ffmpeg" && quiet ffmpeg ./configure --prefix="$out" --enable-static --disable-shared --enable-pic --disable-programs --disable-doc --disable-autodetect \
    --disable-network --disable-avdevice --disable-avfilter --disable-everything --enable-libdav1d --enable-libopenh264 --pkg-config-flags=--static \
    --enable-decoder=h264,hevc,vp8,vp9,mpeg4,mjpeg,gif,opus,vorbis,aac,mp3,mp3float,flac,alac,ac3,pcm_s16le,pcm_s24le,pcm_s32le,pcm_f32le,pcm_u8,pcm_s16be,libdav1d \
    --enable-encoder=libopenh264 --enable-demuxer=mov,matroska,ogg,mp3,wav,flac,aac,gif --enable-parsers --enable-bsfs &&
    quiet ffmpeg make -j"$jobs" && quiet ffmpeg make install)

echo "curl"
take curl fc2186817a3966cc99567da5d7284bcd5ed0538d654a634f666ebeeeebe4b174 https://curl.se/download/curl-8.24.0.tar.xz COPYING
(cd "$top/src/curl" && quiet curl ./configure --prefix="$out" --disable-shared --enable-static --with-openssl --with-zlib --without-libpsl --without-brotli --without-zstd \
    --without-nghttp2 --without-libidn2 --without-libssh2 --disable-ldap --disable-manual --disable-docs --disable-ftp --disable-file --disable-dict --disable-telnet --disable-tftp \
    --disable-pop3 --disable-imap --disable-smtp --disable-smb --disable-gopher --disable-mqtt --disable-rtsp --enable-websockets &&
    quiet curl make -j"$jobs" && quiet curl make install)

echo "RNNoise"
take rnnoise 90fce4b00b9ff24c08dbfe31b82ffd43bae383d85c5535676d28b0a2b11c0d37 https://github.com/xiph/rnnoise/releases/download/v0.2/rnnoise-0.2.tar.gz COPYING
(cd "$top/src/rnnoise" && quiet rnnoise ./configure --prefix="$out" --disable-shared --with-pic --disable-examples --disable-doc --enable-x86-rtcd && quiet rnnoise make -j"$jobs" && quiet rnnoise make install)

echo "WebRTC's audio processing"
take webrtc-audio-processing 95552fc17faa0202133707bbb3727e8c2cf64d4266fe31bfdb2298d769c1db75 https://freedesktop.org/software/pulseaudio/webrtc-audio-processing/webrtc-audio-processing-1.3.tar.gz COPYING
(cd "$top/src/webrtc-audio-processing" && export CXXFLAGS="$CXXFLAGS -include cstdint" && quiet webrtc meson setup b --prefix="$out" --libdir=lib --buildtype=release -Ddefault_library=static && quiet webrtc ninja -C b install)

# Of these the distribution's own are linked in: they come first where the linker looks.
for l in opus sodium crypto ssl z; do cp "$(cc -print-file-name=lib$l.a)" "$out/lib/"; done
cp "$(dirname "$(cc -print-file-name=libabsl_strings.a)")"/libabsl_*.a "$out/lib/"
for p in libopus0 libsodium23 libssl3t64 zlib1g libabsl-dev; do cp "/usr/share/doc/$p/copyright" "$out/licenses/$p"; done
open_up
touch "$out/whole"
