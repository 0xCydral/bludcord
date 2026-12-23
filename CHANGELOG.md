# Changes

What people who use bludcord will notice, newest first.

## Unreleased

- Calls: everybody sits in the light of their own picture, large and sharp, and blood rises in the place of whoever speaks. A
  full call keeps everybody's name, and a camera or a shared screen is given the room. Settings, profiles, the switcher and forms are
  laid out anew.
- Shared screens and cameras can be looked at closer: the wheel zooms to what is under the mouse, up to four times, pulling moves
  the picture, Ctrl + and Ctrl - and Ctrl 0 do it by keys. A click gives it the stage, two clicks the whole window, Escape goes
  back a step. A finer picture is fetched for it when there is one.
- Signing in: the code for the phone stands on the first page from the start, beside the way through the browser.
- Signing in on Windows: the browser window is an ordinary window with its address bar, in the default browser when it
  can be steered (Chrome, Chromium, Brave, Vivaldi, Edge or Opera), otherwise in another that is there, with a sentence
  saying why. The private browser profile refuses account sign-in and sync from its first start; a profile left by a
  crash is removed at the next start; errors say what happened and name the QR code and token as other ways.
- Windows: calls with camera, screen sharing (with its sound) and end-to-end encryption, the soundboard, voice messages,
  and films and sounds in the window, through `bludcord-av.exe` beside `bludcord.exe`. It needs Windows 10 1903 or newer,
  x86-64 and AVX2. It is cross-built on Linux with llvm-mingw; its tests run by a machine, and it has not been used by a
  person or tried against Discord's own servers yet.
- Windows: the window's title bar, taskbar and notifications show bludcord's own red drop. Closing the window keeps
  bludcord running beside the clock: click the icon to bring the window back, right-click it to open the window, mute or
  unmute, leave a call or quit. **Keep running when closed** in the settings turns that off, and starting `bludcord.exe`
  again brings the running window to the front instead of opening a second one.

## 0.1.0

The first release, for Linux, macOS (Apple's processors) and Windows.

- Servers, channels, threads, forums, private and group conversations, friends, search, reactions, pins, polls, files,
  GIFs, stickers and emoji; making and running servers; slash commands, buttons and forms of bots.
- Chains: one conversation of a busy channel, beside it.
- Linux: calls with camera, screen sharing and end-to-end encryption, films in the window, voice messages. Calls have been
  tried against made-up voice servers, not yet against Discord's own.
- macOS and Windows: no calls or voice messages yet, and films open in the browser. Both have been built and drawn by a machine,
  but not used by anyone yet.
