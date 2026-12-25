`desk` is this project's own. `ui` is Blood's package, copied from https://github.com/anomalyco/blood at v0.0.23 (MIT, see LICENSE), for
what is changed in it. To move it to a newer Blood: merge the original's change from this version to the new one into this folder, go through the
list below, and compare pictures of `krew --demo` before and after. Changes from the original:

- test files are left out, and the manifests no longer list them
- `ui` finds wgpu-native in `ui/linux/third_party/wgpu`, where `build.sh` puts it
- `ui` gives the mouse the shapes of the desktop's own theme under X11 (`x11_load_cursor`); the original always takes the old ones of the X server
- `ui` can say what shape that should be: `Style.cursor`, `Scene.pointer_shape`, `Runner.pointer_shape` (a hand on
  what can be clicked, the text cursor on fields); and where the mouse is and whether that is inside of a
  node: `pointer_at`, `hovers_within`; and which control has the keyboard: `Runner.keyed`
- `ui` passes on the right and the middle mouse button; the original drops them on every system
- `ui` looks for characters its fonts lack in all installed fonts, through fontconfig (`fallback_linux.h`), and
  measures text with the same choice; the original tries one more font
- `ui` holds up to 1024 pictures at once instead of 256, on every system
- `ui` opens each font once, for drawing and measuring alike (`faces_linux.h`); the original opens it for each
- `ui` starts with a 512 pixel sheet for its letters and grows it to 2048 when it is full; the original always
  takes 2048. A letter that finds no room is drawn in the same frame, after the sheet was made larger or emptied
- `ui` asks wgpu for Vulkan alone, so a start does not wait for OpenGL to be tried as well
- `ui` can show a part of a picture (`View.image_part`; its shaders always could), and has a shape of the mouse for what can
  be pulled any way (`PointerCursor.Move`)
- a timer can belong to one window (`Shell.every_own`): its message goes there, and the others are not drawn anew for it. On Windows several
  windows wait as one does; the original looks every 16 ms as soon as there are two
- a view also says which window it is in (`View.place`), since each window has pictures of its own
- a view carries a number for the program (`View.look`), by which Krew tells its themes apart where it draws, and how wide
  the thinnest line is (`View.hair`)
- `ui` lets files be dragged into the window, on every system (`ui.FileDrops` and `ui.dropped_files` in `drops.blood`,
  `ui_drops.c`); the original takes no drops
- `ui.desktop` is copied with it, since its names clash with these when it comes from Blood; its services for the
  host, the vault and the notifications are `shareable`, so that they can be used from a task
- `ui`'s Windows shell gives a window the program's own icon (resource 1) as its big and small icon for the window's
  DPI, again when the DPI changes, and brings a window that is asked to show again to the front
- `ui` can put the edges of boxes with sharp corners on whole pixels (`Window.set_pixels`); the original blurs them where a
  point is one and a half pixels
- `Window.set_ui_scale` goes to 2.0 on every system and leaves the window, and the least size it may have, as large as they
  are; the original goes to 1.6 on Linux and Windows and makes the window larger with it
- `ui` scrolls on Windows by as many lines a notch as are set there, 100 points at first; the original always takes 24. And
  where it waits for a time, it does so by an exact timer: Windows' own timeouts are up to 15 ms late, and what moves stutters. For an
  animation it waits for the screen's word that it takes another picture, as the original does
- `ui` can tell whether anybody can see a window (`Window.in_sight`): put away, on another desktop or wholly behind another one,
  on Windows and macOS; on Linux it always says yes
- `ui` tells whether a window fills the screen, whoever asked for that (`WindowHost.is_fullscreen`)

Taken back since, because Blood 0.0.23 does it itself: `http` sends a caller's own `User-Agent`, so it and `abi` come from Blood again
(`workspace.blood` grants `http` what it brings along); the mouse has its shape on Wayland and under X11; nothing stays lit when the mouse
leaves a window.
