#!/usr/bin/env python3
"""parting.py KREW : `--forget` and `--quit` as a setup calls them while Krew is being removed.

By then the program lies in `.setup-<run>/old/1` inside its folder, on its own, and may be called twice. It has to end by itself, soon,
with nobody to ask and nothing to show. All folders are made up. A test server is named, so the credential store is not touched.
"""
import os, shutil, subprocess, sys, tempfile, time

WINDOWS = os.name == "nt" or sys.argv[1].endswith(".exe")
runner = ["wine"] if WINDOWS and os.name != "nt" else []
# Starting wine itself takes a while; the program alone has two seconds.
SOON = 2.0 if not runner else 6.0
work = tempfile.mkdtemp(prefix="krew-parting-")
wrong = 0


def check(what, good, more=""):
    global wrong
    wrong += not good
    print(("ok    " if good else "WRONG ") + what + ("" if good else f"   {more}"), flush=True)


def put(path, text="x"):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        f.write(text)


# Alone, as after the move: neither the helper nor a library nor its letters are beside it.
app = os.path.join(work, "Krew", ".setup-1a2b", "old", "1", "krew" + (".exe" if WINDOWS else ""))
os.makedirs(os.path.dirname(app))
shutil.copyfile(sys.argv[1], app)
os.chmod(app, 0o755)
config, cache = os.path.join(work, "config"), os.path.join(work, "cache")
env = {k: v for k, v in os.environ.items() if not k.upper().startswith("KREW") and k not in ("DISPLAY", "WAYLAND_DISPLAY", "DBUS_SESSION_BUS_ADDRESS")}
env.update(KREW_TEST_SERVER="127.0.0.1:1", APPDATA=config, LOCALAPPDATA=cache, XDG_CONFIG_HOME=config, XDG_CACHE_HOME=cache)
if runner:
    # Wine has folders of its own for these, whatever it is told.
    env.update(WINEPREFIX=os.path.join(work, "wine"), WINEDEBUG="-all")
    for k in ("XDG_CONFIG_HOME", "XDG_CACHE_HOME"):
        del env[k]
    subprocess.run(["wine", "cmd", "/c", "exit"], env=env, stdin=subprocess.DEVNULL, capture_output=True, timeout=90)
    users = os.path.join(work, "wine", "drive_c", "users")
    home = next(os.path.join(users, u) for u in os.listdir(users) if u != "Public")
    config, cache = os.path.join(home, "AppData", "Roaming"), os.path.join(home, "AppData", "Local")


def call(word, more=None):
    """Its code and how long it took. No screen, no desktop, nothing to read from; None when it still ran after 20 seconds."""
    began = time.monotonic()
    try:
        p = subprocess.run([*runner, app, word], env={**env, **(more or {})}, cwd=os.path.dirname(app), stdin=subprocess.DEVNULL, capture_output=True, timeout=20)
        return p.returncode, time.monotonic() - began
    except subprocess.TimeoutExpired:
        return None, 20.0


def fill():
    for name in ("krew", "bludcord"):
        put(os.path.join(config, name, "prefs.json"), "{}")
        put(os.path.join(config, name, "token"))
        for f in ("past.json", "drafts.json", os.path.join("media", "a", "b.png")):
            put(os.path.join(cache, name, f))


def left():
    return sorted(f"{word}/" + os.path.relpath(os.path.join(d, f), top).replace("\\", "/") for word, top in (("config", config), ("cache", cache))
                  for name in ("krew", "bludcord") for d, _, all_ in os.walk(os.path.join(top, name)) for f in all_)


STAYS = ["config/bludcord/prefs.json", "config/krew/prefs.json"]
fill()
code, took = call("--forget")
check(f"forget: from the setup's folder, alone, without a screen ({took:.2f} s)", code == 0 and took < SOON, (code, took))
check("forget: the sign-in and the messages are gone, the settings are there", left() == STAYS, left())
code, took = call("--forget")
check(f"forget: a second time is no error ({took:.2f} s)", code == 0 and took < SOON and left() == STAYS, (code, took, left()))
for top in (config, cache):
    for name in ("krew", "bludcord"):
        shutil.rmtree(os.path.join(top, name), ignore_errors=True)
code, took = call("--forget")
check("forget: nor is a computer where nothing ever was", code == 0 and left() == [], (code, left()))

# Something in the cache is a link to elsewhere: only the link goes.
if not WINDOWS:
    fill()
    put(os.path.join(work, "mine", "photo.png"))
    os.symlink(os.path.join(work, "mine"), os.path.join(cache, "krew", "link"))
    code, _ = call("--forget")
    check("forget: a link is not followed", code == 0 and os.path.exists(os.path.join(work, "mine", "photo.png")) and left() == STAYS, (code, left()))
    # A folder that cannot be emptied: the messages go all the same, and it says so and does not wait.
    fill()
    held = os.path.join(cache, "krew", "media", "a")
    os.chmod(held, 0o500)
    code, took = call("--forget")
    os.chmod(held, 0o700)
    if os.geteuid():
        check("forget: what cannot be removed holds back nothing else", code == 1 and took < SOON and left() == ["cache/krew/media/a/b.png", *STAYS], (code, took, left()))

# Another copy runs from the real folder. `--quit` is for the copy of its own folder and finds none here; neither waits for the other.
fill()
code, took = call("--quit")
check(f"quit: from the setup's folder there is nobody to end ({took:.2f} s)", code == 0 and took < SOON, (code, took))
check("quit: and it takes nothing along", len(left()) == 10, left())
if WINDOWS and not runner:
    main = os.path.join(work, "Krew", "krew.exe")
    shutil.copyfile(sys.argv[1], main)
    tag = f"parting-{os.getpid()}"
    p = subprocess.Popen([main, "--hidden"], env={**env, "KREW_TEST_TRAY": tag, "KREW_TEST_RUN": tag})
    time.sleep(4)
    code, took = call("--quit")
    check(f"quit: the Krew of another folder runs on ({took:.2f} s)", code == 0 and took < SOON and p.poll() is None, (code, took, p.poll()))
    code, took = call("--forget")
    check(f"forget: does not wait for a Krew that runs ({took:.2f} s)", code is not None and took < SOON and p.poll() is None, (code, took, p.poll()))
    check("forget: and the sign-in is gone all the same", not [x for x in left() if x.endswith("token")], left())
    q = subprocess.run([main, "--quit"], env=env, timeout=20).returncode
    check("quit: from its own folder it is found and ends well", q == 10 and p.wait(5) == 0, (q, p.poll()))
    # Whoever quits Krew and starts it at once: the one that goes has no window any more, but its name still lies there for a moment.
    import ctypes
    from ctypes import wintypes
    k32, u32 = ctypes.WinDLL("kernel32"), ctypes.WinDLL("user32")
    k32.CreateMutexW.restype, k32.CloseHandle.argtypes = wintypes.HANDLE, [wintypes.HANDLE]
    u32.FindWindowW.argtypes, u32.FindWindowW.restype = [wintypes.LPCWSTR] * 2, wintypes.HWND
    name = f"krew-test-{tag}-{os.environ['USERNAME']}"
    held = k32.CreateMutexW(None, True, "Local\\" + name)
    p = subprocess.Popen([main, "--hidden"], env={**env, "KREW_TEST_TRAY": tag, "KREW_TEST_RUN": tag})
    time.sleep(3)
    waits = p.poll() is None and not u32.FindWindowW("KrewTrayWindow", name)
    k32.CloseHandle(held)
    end = time.monotonic() + 8
    while not (up := u32.FindWindowW("KrewTrayWindow", name)) and time.monotonic() < end:
        time.sleep(0.05)
    check("start: waits for one that is just quitting, and then comes up", waits and up, (waits, up, p.poll()))
    if p.poll() is None:
        q = subprocess.run([main, "--quit"], env=env, timeout=20).returncode
        p.wait(5)

shutil.rmtree(work, ignore_errors=True)
print("all well" if not wrong else f"{wrong} wrong")
sys.exit(bool(wrong))
