#!/usr/bin/env python3
"""How long Krew takes to quit, and where that time goes: quit.py KREW [TIMES] [--load N] [--stuck STEP] [--most SECONDS]

On Windows it is told to quit from its menu beside the clock, half of the times with its window open; elsewhere its script comes to an end.
Discord is made up, and so are the settings. `--load N` keeps N programs busy meanwhile. `--stuck STEP` lets it get stuck for 20 seconds
at one of its steps, such as "the window is gone": then it has to end itself. Fails when one time took longer than SECONDS (1), when the
end was not code 0, or when the settings were not written.
"""
import json, os, shutil, socket, subprocess, sys, tempfile, threading, time

here = os.path.dirname(os.path.abspath(__file__))
WINDOWS = os.name == "nt"


def word(name, other):
    return sys.argv[sys.argv.index(name) + 1] if name in sys.argv else other


app = os.path.abspath(sys.argv[1])
times = int(sys.argv[2]) if len(sys.argv) > 2 and sys.argv[2].isdigit() else 12
load, stuck, most = int(word("--load", 0)), word("--stuck", ""), float(word("--most", 1))


def ask_to_quit(tag, wait):
    """The menu's own message to the window beside the clock."""
    import ctypes
    from ctypes import wintypes
    u = ctypes.WinDLL("user32")
    u.FindWindowW.argtypes, u.FindWindowW.restype = [wintypes.LPCWSTR] * 2, wintypes.HWND
    u.PostMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
    end, at = time.monotonic() + 15, None
    while not at and time.monotonic() < end:
        at = u.FindWindowW("KrewTrayWindow", f"krew-test-{tag}-{os.environ['USERNAME']}")
        time.sleep(0.02)
    time.sleep(wait)
    asked = time.monotonic()
    u.PostMessageW(at, 0x111, 4, 0)
    return asked


def once(n):
    work = tempfile.mkdtemp(prefix="krew-quit-")
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        port = s.getsockname()[1]
    server = subprocess.Popen([sys.executable, os.path.join(here, "fake_discord.py"), str(port), work + "/log"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    tag, wait = f"quit-{os.getpid()}-{n}", (0.2, 2, 5)[n // 2 % 3]
    env = {k: v for k, v in os.environ.items() if not k.upper().startswith("KREW")}
    env.update(APPDATA=work + "/config", LOCALAPPDATA=work + "/cache", XDG_CONFIG_HOME=work + "/config", XDG_CACHE_HOME=work + "/cache", KREW_TEST_SERVER=f"127.0.0.1:{port}",
               KREW_TOKEN="test-token", KREW_AV_TEST="1", KREW_TEST_RUN=tag, KREW_TIMES="1", **({"KREW_TEST_TRAY": tag} if WINDOWS else {}), **({"KREW_TEST_STUCK": stuck} if stuck else {}))
    args = [app] + (["--hidden"] if n % 2 else []) if WINDOWS else [app, "--play", work + "/play"]
    open(work + "/play", "w").write(f"wait {int(wait * 1000) + 700}\n")
    p = subprocess.Popen(args, env=env, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    said, asked = [], [None]

    def listen():
        for l in p.stderr:
            said.append(l.decode("utf-8", "replace").rstrip())
            if "quit asked" in said[-1] and not asked[0]:
                asked[0] = time.monotonic()

    ears = threading.Thread(target=listen, daemon=True)
    ears.start()
    if WINDOWS:
        asked[0] = ask_to_quit(tag, wait)
    try:
        code = p.wait(40)
    except subprocess.TimeoutExpired:
        p.kill()
        code = None
    gone = time.monotonic()
    ears.join(2)
    took = gone - (asked[0] or 0)
    try:
        kept = bool(json.load(open(work + "/config/krew/prefs.json")))
    except (OSError, ValueError):
        kept = False
    good = took <= most and code == 0 and kept
    print(f"{'ok   ' if good else 'WRONG'} {'beside the clock' if WINDOWS and n % 2 else 'window open'}, after {wait} s: {took:.3f} s, code {code}{'' if kept else ', settings not kept'}", flush=True)
    if not good:
        print("      " + "\n      ".join(said[-9:]), flush=True)
    server.kill()
    server.wait()
    shutil.rmtree(work, ignore_errors=True)
    return took, good


if __name__ == "__main__":
    busy = [subprocess.Popen([sys.executable, "-c", "while True: pass"]) for _ in range(load)]
    try:
        got = [once(n) for n in range(times)]
    finally:
        for b in busy:
            b.kill()
            b.wait()
    all_ = sorted(t for t, _ in got)
    bad = sum(not g for _, g in got)
    print(f"{times} times: {all_[len(all_) // 2]:.3f} s in the middle, {all_[-1]:.3f} s at most; " + (f"{bad} WRONG" if bad else "all well"))
    sys.exit(bool(bad))
