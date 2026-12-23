# bludcord-av

The program beside `bludcord` for calls, screen shares, and the videos and sounds in messages. `bludcord`
starts it when it is needed and talks to it in lines of JSON; [PROTOCOL.md](PROTOCOL.md) has them all.

## Building

    ./build.sh OUTDIR          # leaves OUTDIR/bludcord-av and OUTDIR/libdave.so, which belong together

It needs a C++20 compiler, curl, and these libraries with their headers: opus, libpulse, libpipewire,
FFmpeg (avformat, avcodec, swscale, swresample, avutil), libsodium, OpenSSL's libcrypto, libcurl with
WebSockets, libsystemd, webrtc-audio-processing 1, rnnoise. Discord's libdave (MIT) is fetched once,
with its checksum checked, into `third_party/`; its licences are in `third_party/libdave/licenses` and
must go along with `libdave.so`. `third_party/` and `.build/` can be deleted at any time.

`BLUDCORD_AV_LOG=1` makes it say what it does on its error output. Tokens and keys are never in there.

## How it is put together

| `src/` | |
|---|---|
| `main` | reads commands, keeps time, ends when its input or its parent does |
| `call`, `rtp`, `voice`, `dave` | a call: gateway, packets, one person's voice, end-to-end encryption |
| `video`, `camera`, `screen` | decoding what is watched, encoding what is shown |
| `play`, `web`, `film` | the player; all its reading goes through libcurl; pictures handed to `bludcord` |
| `sound`, `pulse`, `ogg` | microphone, mixing, chimes, recordings |
| `sandbox` | no new privileges, and (Landlock) no files but those it needs |

FFmpeg opens nothing by itself: no files, no playlists, no other addresses. Calls are only made to
`wss://`, and to `ws://` on this machine.

## Testing

    test/run.sh                # everything, about half a minute
    test/run.sh camera sounds  # only these
    test/run.sh asan           # with sanitizers, and fuzzing; about a minute
    test/run.sh asan fuzz      # only the fuzzing

`test/server.py` stands in for Discord's voice servers and `test/mls.py` for its part in the
encryption groups; the real libdave is on both ends. Sound, screen and camera are made up: the tests
bring their own D-Bus, PipeWire and PulseAudio, and never reach the desktop's. They need Python 3,
the `ffmpeg` program, PipeWire with WirePlumber, `pactl`, `pacat` and `dbus-daemon`; the voice gate and
echo checks also want the sounds of `alsa-utils`, and pass with a word about it without them.
With `BLUDCORD_AV_TEST=1` the program takes made-up devices (`tone:440`, `quiet:`, `raw:/file`, …) and
plays from `http://` too.

## Not done

- Never run against the real Discord; what it does there is from the documentation only.
- Sends H264 alone, encoded by the processor, in one size. Receives H264, H265, VP8, VP9 and AV1.
- The bitrate follows losses and the server's word, not growing delay.
- Screens that a compositor offers only as GPU memory (dmabuf) cannot be shared.
- A priority speaker does not make the others softer. One camera or screen for each call at a time.
- libdave 1.3.0 crashes on some empty fields inside encryption messages. Empty messages are kept
  from it; a member of the same call could still craft one that ends the helper.
