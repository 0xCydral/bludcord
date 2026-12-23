# Changes

What people who use bludcord will notice, newest first.

## Unreleased

- Signing in on Windows: the browser window is an ordinary window with its address bar, in the default browser when it
  can be steered (Chrome, Chromium, Brave, Vivaldi, Edge or Opera), otherwise in another that is there, with a sentence
  saying why. The private browser profile refuses account sign-in and sync from its first start; a profile left by a
  crash is removed at the next start; errors say what happened and name the QR code and token as other ways.
- Windows: calls with camera, screen sharing (with its sound) and end-to-end encryption, the soundboard, voice messages,
  and films and sounds in the window, through `bludcord-av.exe` beside `bludcord.exe`. It needs Windows 10 1903 or newer,
  x86-64 and AVX2. It is cross-built on Linux with llvm-mingw; its tests run by a machine, and it has not been used by a
  person or tried against Discord's own servers yet.

## 0.1.0

The first release, for Linux, macOS (Apple's processors) and Windows.

- Servers, channels, threads, forums, private and group conversations, friends, search, reactions, pins, polls, files,
  GIFs, stickers and emoji; making and running servers; slash commands, buttons and forms of bots.
- Chains: one conversation of a busy channel, beside it.
- Linux: calls with camera, screen sharing and end-to-end encryption, films in the window, voice messages. Calls have been
  tried against made-up voice servers, not yet against Discord's own.
- macOS and Windows: no calls or voice messages yet, and films open in the browser. Both have been built and drawn by a machine,
  but not used by anyone yet.
