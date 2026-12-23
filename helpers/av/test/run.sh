#!/bin/sh
# Builds bludcord-av and checks it from end to end: run.sh [asan] [name of a check]...
# With asan: built with the address and undefined behaviour sanitizers, and fuzzed for a while too
# (run.sh asan fuzz: only that).
# No Discord, no sound card, no camera and no screen of this computer is touched.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
kind=plain
[ "${1:-}" != asan ] || { kind=asan; shift; }
out=${BLUDCORD_AV_OUT:-$here/../.build/test}/$kind
mkdir -p "$out"
"$here/../build.sh" "$out/bin" $kind
fuzzers=
if [ $kind = asan ]; then
    export SLOW=3 JOBS="${JOBS:-6}" UBSAN_OPTIONS=print_stacktrace=1
    if [ "${1:-fuzz}" = fuzz ]; then
        objects=$(ls "$here"/../.build/asan/*.o | grep -v /main.o)
        libs=$(pkg-config --libs opus libpulse libpipewire-0.3 libavformat libavcodec libswscale libswresample libavutil libsodium libcrypto libcurl libsystemd webrtc-audio-processing-1 rnnoise)
        dave=$here/../third_party/libdave
        c++ -std=c++20 -O1 -g -w -fsanitize=address,undefined -fno-sanitize-recover=undefined -isystem "$dave/include" -isystem /usr/include/opus \
            "$here/fuzz.cpp" $objects -o "$out/bin/fuzz" "$dave/lib/libdave.so" $libs -Wl,-rpath,'$ORIGIN'
        for seed in ${SEEDS:-1 2 3 4}; do
            "$out/bin/fuzz" ${FUZZ_SECONDS:-40} $seed > "$out/fuzz.$seed" 2>&1 &
            fuzzers="$fuzzers $!"
        done
    fi
fi
bad=0
[ "${1:-}" = fuzz ] || python3 "$here/check.py" "$out/bin/bludcord-av" "$out" "$@" || bad=1
set -- ${SEEDS:-1 2 3 4}
for p in $fuzzers; do
    n=$1
    shift
    if wait "$p"; then echo "ok   fuzz $n: $(tail -1 "$out/fuzz.$n")"
    else bad=1; echo "FAIL fuzz $n"; tail -60 "$out/fuzz.$n"; fi
done
exit $bad
