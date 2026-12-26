#!/usr/bin/env python3
"""Runs a built Krew, unseen, against tools/fake_discord.py and checks what it asked for.

    tools/end_to_end.py path/to/krew [FOLDER FOR PICTURES [ONLY THESE RUNS]]

Its settings, cache and saved files go to a temporary folder. SLOW=2 gives it twice the time for everything, for
machines without a graphics card.
"""
import base64, hashlib, json, os, re, shutil, signal, socket, subprocess, sys, tempfile, threading, time, urllib.request

here = os.path.dirname(os.path.abspath(__file__))
WINDOWS = os.name == "nt"
app = os.path.abspath(sys.argv[1])
shots = os.path.abspath(sys.argv[2]) if len(sys.argv) > 2 else tempfile.mkdtemp(prefix="krew-shots-")
os.makedirs(shots, exist_ok=True)


def commands():
    """What runs on this Windows, as numbers and command lines; none at all when Windows does not tell."""
    ps = ("$ProgressPreference='SilentlyContinue';"
          "[Console]::OutputEncoding=[Text.Encoding]::UTF8;"
          "Get-CimInstance Win32_Process | Where-Object { $_.CommandLine } | ForEach-Object {"
          " $s = $_.CommandLine -replace \"`r\",\" \" -replace \"`n\",\" \";"
          " Write-Output (\"{0}`t{1}\" -f $_.ProcessId, $s) }")
    enc = base64.b64encode(ps.encode("utf-16-le")).decode()
    out = subprocess.run(["powershell", "-NoProfile", "-NonInteractive", "-EncodedCommand", enc],
                         capture_output=True, text=True, encoding="utf-8", errors="replace").stdout
    lines = [line.partition("\t") for line in out.splitlines()]
    return [(int(pid), cmd.replace("\\", "/").lower()) for pid, _, cmd in lines if pid.isdigit()]


def sweep(top, running, now):
    """Removes what a run of this test left in `top` when it was stopped: over an hour old, and named by nothing that runs."""
    gone = []
    for name in os.listdir(top):
        path = os.path.join(top, name)
        if not name.startswith("krew-test-") or os.path.islink(path) or not os.path.isdir(path):
            continue
        if now - os.path.getmtime(path) < 3600 or any(name.lower() in cmd for _, cmd in running):
            continue
        shutil.rmtree(path, ignore_errors=True)
        gone.append(name)
    return gone


if WINDOWS and (running := commands()):
    sweep(tempfile.gettempdir(), running, time.time())
work = tempfile.TemporaryDirectory(prefix="krew-test-")
failed, skipped = [], []
SLOW = float(os.environ.get("SLOW", "1"))
if WINDOWS:
    def find_browser():
        # The same places desk.browsers looks, in the order it takes them.
        for exe in ("Google\\Chrome\\Application\\chrome.exe", "Chromium\\Application\\chrome.exe",
                    "BraveSoftware\\Brave-Browser\\Application\\brave.exe", "Vivaldi\\Application\\vivaldi.exe",
                    "Microsoft\\Edge\\Application\\msedge.exe"):
            for top in ("PROGRAMFILES", "PROGRAMFILES(X86)", "LOCALAPPDATA"):
                base = os.environ.get(top)
                if base:
                    path = os.path.join(base, exe)
                    if os.path.exists(path):
                        return path
        return None
    CHROME = find_browser()
else:
    CHROME = next(filter(None, map(shutil.which, ("google-chrome-stable", "chromium", "google-chrome", "brave"))), None)
if WINDOWS and os.environ.get("KREW_TEST_BROWSER"):
    CHROME = os.environ["KREW_TEST_BROWSER"]
helper = os.path.join(os.path.dirname(app), "krew-av.exe" if WINDOWS else "krew-av")
DOT = "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk+M9QDwADhgGAWjR9awAAAABJRU5ErkJggg=="


def check(what, good, more=""):
    print(("ok    " if good else "WRONG ") + what + ("" if good else f"   {more}"))
    if not good:
        failed.append(what)


def skip(what, why):
    print(f"skip  {what}   {why}")
    skipped.append(what)


def diff_images(one, two, where):
    """ImageMagick's normalized RMSE between two crops, or Pillow on Windows."""
    if WINDOWS:
        from PIL import Image, ImageChops, ImageStat    # pip install pillow
        m = re.fullmatch(r"(\d+)x(\d+)\+(\d+)\+(\d+)", where)
        width, height, x, y = map(int, m.groups())
        box = (x, y, x + width, y + height)
        first, second = Image.open(one).convert("RGB").crop(box), Image.open(two).convert("RGB").crop(box)
        parts = ImageStat.Stat(ImageChops.difference(first, second)).rms
        return (sum(v * v for v in parts) / len(parts)) ** 0.5 / 255.0
    out = subprocess.run(["magick", "compare", "-metric", "RMSE", "-extract", where, one, two, "null:"], capture_output=True, text=True).stderr
    return float(out.split("(")[-1].rstrip(") \n") or 0)


def moved(a, b, where):
    """The difference between two pictures of the `pictures` run."""
    return diff_images(os.path.join(shots, f"pictures-{a}.png"), os.path.join(shots, f"pictures-{b}.png"), where)


def differ(name, a, b, where):
    """The difference between two pictures of the run `name`."""
    return diff_images(os.path.join(shots, f"{name}-{a}.png"), os.path.join(shots, f"{name}-{b}.png"), where)


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def dark_share(path):
    """How much of the middle of a picture is bare ground."""
    if WINDOWS:
        from PIL import Image    # pip install pillow
        im = Image.open(path).convert("L")
        w, h = im.size
        middle = im.crop((w // 4, h // 5, w - w // 4, h - h // 5)).histogram()
        return sum(middle[:77]) / sum(middle)
    out = subprocess.run(["magick", path, "-gravity", "center", "-crop", "50%x60%+0+0", "+repage", "-colorspace", "Gray", "-threshold", "30%", "-format", "%[fx:1-mean]", "info:"], capture_output=True, text=True).stdout
    return float(out or 1)


HELD_BACK = 24    # seconds; Krew once gave a browser 20


def child_of(parent, name):
    """The number of a program that `parent` has started, on Windows; 0 while there is none."""
    import ctypes
    from ctypes import wintypes

    class Entry(ctypes.Structure):
        _fields_ = [("size", wintypes.DWORD), ("usage", wintypes.DWORD), ("pid", wintypes.DWORD), ("heap", ctypes.c_size_t), ("module", wintypes.DWORD), ("threads", wintypes.DWORD),
                    ("parent", wintypes.DWORD), ("base", wintypes.LONG), ("flags", wintypes.DWORD), ("name", wintypes.WCHAR * 260)]
    k = ctypes.WinDLL("kernel32")
    k.CreateToolhelp32Snapshot.restype = wintypes.HANDLE
    k.Process32FirstW.argtypes = k.Process32NextW.argtypes = [wintypes.HANDLE, ctypes.POINTER(Entry)]
    k.CloseHandle.argtypes = [wintypes.HANDLE]
    all_, e, found = k.CreateToolhelp32Snapshot(2, 0), Entry(), 0
    e.size = ctypes.sizeof(Entry)
    more = k.Process32FirstW(all_, ctypes.byref(e))
    while more and not found:
        if e.parent == parent and e.name.lower() == name.lower():
            found = e.pid
        more = k.Process32NextW(all_, ctypes.byref(e))
    k.CloseHandle(all_)
    return found


def freeze(pid, seconds):
    """Stops a program on Windows for a while, as a computer does that has no time for it."""
    import ctypes
    from ctypes import wintypes
    k, nt = ctypes.WinDLL("kernel32"), ctypes.WinDLL("ntdll")
    k.OpenProcess.restype = wintypes.HANDLE
    nt.NtSuspendProcess.argtypes = nt.NtResumeProcess.argtypes = k.CloseHandle.argtypes = [wintypes.HANDLE]
    h = k.OpenProcess(0x0800, False, pid)
    if not h or nt.NtSuspendProcess(h) < 0:
        return False
    time.sleep(seconds)
    nt.NtResumeProcess(h)
    k.CloseHandle(h)
    return True


def like_appdata(folder):
    """Gives a folder the rights that Windows gives a person's own %APPDATA%: them, the system and administrators, and nothing from above."""
    subprocess.run(["icacls", folder, "/inheritance:r", "/grant:r", f"*{own_sid()}:(OI)(CI)F", "*S-1-5-18:(OI)(CI)F", "*S-1-5-32-544:(OI)(CI)F"], check=True, capture_output=True)


def own_sid():
    return subprocess.run(["whoami", "/user", "/fo", "csv", "/nh"], capture_output=True, text=True, check=True).stdout.strip().split('","')[1].strip('"')


def for_its_owner_alone(path):
    """Whether only the user may read a file, and on Windows the system and administrators, who may read everything."""
    if not WINDOWS:
        return os.stat(path).st_mode & 0o777 == 0o600
    ps = ("$a = (Get-Acl -LiteralPath $env:KREW_TEST_FILE).GetAccessRules($true, $true, [Security.Principal.SecurityIdentifier]);"
          " $a | Where-Object { $_.AccessControlType -eq 'Allow' } | ForEach-Object { $_.IdentityReference.Value }")
    who = set(subprocess.run(["powershell", "-NoProfile", "-NonInteractive", "-Command", ps], capture_output=True, text=True, env=dict(os.environ, KREW_TEST_FILE=path)).stdout.split())
    return own_sid() in who and who <= {own_sid(), "S-1-5-18", "S-1-5-32-544"}


def browsers(name):
    """The processes of the browser that a run opened."""
    found = []
    if WINDOWS:
        want = f"--user-data-dir={work.name}/{name}/".replace("\\", "/").lower()
        return [pid for pid, cmd in commands() if want in cmd]
    for p in filter(str.isdigit, os.listdir("/proc")):
        try:
            if f"--user-data-dir={work.name}/{name}/" in open(f"/proc/{p}/cmdline").read():
                found.append(int(p))
        except OSError:
            pass
    return found


def script(play, name, slow=SLOW, controls=()):
    """What `--play` reads, of what a run says it plays. Where the server has something to do, it says the number of that:
    then both keep in step, however slow the machine is."""
    out, now, due = [], 0.15, sorted((at, i) for i, (at, _) in enumerate(controls))
    for line in map(str.strip, play.strip().split("\n")):
        verb, _, rest = line.partition(" ")
        if verb == "shot":
            line = f"shot {shots}/{name}-{rest}"
        if verb != "wait":
            out.append(line)
            now += 0.06
            continue
        end = now + int(rest) / 1000
        while due and due[0][0] < end:
            at, i = due.pop(0)
            out += [f"wait {int(max(at - now, 0) * 1000 * slow)}", f"say {i}"]
            now = max(at, now)
        out.append(f"wait {int((end - now) * 1000 * slow)}")
        now = end
    assert not due, f"{name} ends before the server is done"
    return "\n".join(out)


class Run:
    """One run of the program with a server of its own."""

    def __init__(self, name, play, token=None, controls=(), before=None, again=None, second=None, slow=SLOW, make_files=None):
        """`controls` has what the server does (or a function) and when, in seconds from the start of `play`; `again` is played in
        a second start, when Discord is out of reach; `second` is played in a second start with Discord and the same folder still there.
        `make_files` makes [name, bytes] files that the file chooser returns."""
        self.port, self.log = free_port(), os.path.join(work.name, f"{name}.log")
        self.home = os.path.join(work.name, name)
        os.makedirs(self.home)
        if before:
            before(self.home)
        picked = []
        for fname, size in (make_files or []):
            path = os.path.join(self.home, fname)
            with open(path, "wb") as f:
                if size <= 256:
                    f.write(b"x" * size)
                else:
                    f.truncate(size)
            picked.append(path)
        extra = {"page": ["lose-script"], "late": ["lose-script"], "bot": ["bot"], "keeper": ["keeper"], "voice": ["voice-messages"], "calls": ["calls"], "peeps": ["calls"], "unread": ["old-read"], "favs": ["favstale"], "tts": ["tts"], "strand": ["strand"], "spanish": ["spanish"]}.get(name, []) + (["follows"] if name in ("forum", "found", "beside") else [])
        server = subprocess.Popen([sys.executable, os.path.join(here, "fake_discord.py"), str(self.port), self.log] + extra)
        try:
            for _ in range(100):
                try:
                    socket.create_connection(("127.0.0.1", self.port), 0.1).close()
                    break
                except OSError:
                    time.sleep(0.05)
            open(os.path.join(self.home, "play"), "w").write(script(play, name, slow, controls))
            drop = {"KREW_TOKEN", "KREW_AV", "KREW_AV_TEST", "KREW_AV_LOG", "KREW_AV_TEST_WINDOW", "KREW_TEST_SERVER", "DBUS_SESSION_BUS_ADDRESS"}
            if WINDOWS:
                config, cache, user = os.path.join(self.home, "config"), os.path.join(self.home, "cache"), os.path.join(self.home, "home")
                run_dir = os.path.join(self.home, "run")
                for folder in (config, cache, user, run_dir):
                    os.makedirs(folder, exist_ok=True)
                if name == "phone":
                    like_appdata(config)
                # Edge looks up the local app data folder under the user profile; without these it
                # sometimes refuses remote debugging as if this were the default data directory.
                for folder in ("AppData/Local", "AppData/Roaming"):
                    os.makedirs(os.path.join(user, folder), exist_ok=True)
                drop |= {"DISPLAY", "WAYLAND_DISPLAY", "PULSE_SERVER", "PIPEWIRE_REMOTE", "KREW_AV_TEST_PORTAL", "KREW_AV_TEST_SINK",
                         "APPDATA", "LOCALAPPDATA", "USERPROFILE", "HOME", "TEMP", "TMP", "XDG_RUNTIME_DIR", "XDG_CONFIG_HOME", "XDG_CACHE_HOME", "XDG_DOWNLOAD_DIR"}
                # Only the page runs need a browser; the others are shown that there is none.
                page = name in ("page", "left", "quits", "captcha", "late", "person")
                if not page:
                    drop |= {"PROGRAMFILES", "PROGRAMFILES(X86)"}
                env = {k: v for k, v in os.environ.items() if k.upper() not in drop}
                env.update(APPDATA=config, LOCALAPPDATA=cache, USERPROFILE=user, HOME=user, TEMP=run_dir, TMP=run_dir)
                if not page:
                    env.update(PROGRAMFILES=os.path.join(self.home, "no-browser"), **{"PROGRAMFILES(X86)": os.path.join(self.home, "no-browser")})
                env.update(KREW_AV=helper, KREW_AV_TEST="1", KREW_AV_LOG="1")
                if page:
                    env["KREW_TEST_OFFSCREEN"] = "1"
                if name == "quits" and CHROME:
                    # A program that leaves at once, as a browser does that starts itself anew.
                    env["KREW_TEST_BROWSER"] = os.path.join(os.environ["SystemRoot"], "System32", "whoami.exe") + "|" + CHROME
            else:
                env = {k: v for k, v in os.environ.items() if k.upper() not in drop}
                # What would show up on the desktop only writes down that it was called.
                tools = os.path.join(self.home, "tools")
                os.makedirs(tools)
                self.photo = os.path.join(self.home, "a photo.png")
                open(self.photo, "wb").write(base64.b64decode(DOT))
                for name_, more in (("notify-send", ""), ("xdg-open", ""), ("zenity", f"echo '{self.photo}'"), ("wl-paste", "exit 1"), ("wl-copy", f"cat > '{self.home}/clipboard'; sleep 20 &"), ("secret-tool", "exit 1"),
                                    ("google-chrome-stable", f"'{CHROME}' --headless=new \"$@\" 4>&1 | tee -a '{self.home}/heard' >&4" if CHROME else "exit 1")):
                    open(f"{tools}/{name_}", "w").write(f"#!/bin/sh\nfor x in {name_} \"$@\"; do printf '%s|' \"$x\"; done >> '{self.home}/called'\necho >> '{self.home}/called'\n{more}\n")
                    os.chmod(f"{tools}/{name_}", 0o755)
                if name == "noticed":
                    # As one that knows of clicks, and is clicked.
                    open(f"{tools}/notify-send", "a").write("sleep 0.4\necho default\n")
                if picked:
                    quoted = " ".join("'" + p.replace("'", "'\\''") + "'" for p in picked)
                    open(f"{tools}/zenity", "w").write(f"#!/bin/sh\nprintf '%s\\n' {quoted}\n")
                    os.chmod(f"{tools}/zenity", 0o755)
                if name == "late" and CHROME:
                    # A browser on a slow computer: it takes longer to answer than Krew once waited for.
                    at = f"{tools}/google-chrome-stable"
                    slow_one = open(at).read().replace("#!/bin/sh\n", f"#!/bin/sh\nsleep {HELD_BACK}\n", 1)
                    open(at, "w").write(slow_one)
                if name == "quits" and CHROME:
                    # The first time it leaves at once, as a browser does that has an update waiting.
                    at = f"{tools}/google-chrome-stable"
                    real = open(at).read().replace("#!/bin/sh\n", f"#!/bin/sh\nif [ ! -e '{self.home}/left once' ]; then touch '{self.home}/left once'; exit 0; fi\n", 1)
                    open(at, "w").write(real)
                env.pop("XDG_RUNTIME_DIR", None)
                run_dir = os.path.join(self.home, "run")
                if name in ("pictures", "voice", "calls", "tts"):
                    # The helper takes made-up devices and plays from this machine only when told that it is a test.
                    os.makedirs(run_dir, mode=0o700, exist_ok=True)
                    env.update(XDG_RUNTIME_DIR=run_dir, KREW_AV_TEST="1")
                env.update(PATH=f"{tools}:{env['PATH']}", XDG_CONFIG_HOME=os.path.join(self.home, "config"), XDG_CACHE_HOME=os.path.join(self.home, "cache"), XDG_DOWNLOAD_DIR=os.path.join(self.home, "saved"))
            if name == "spells":
                env.update(KREW_TEST_WORDS=os.path.join(self.home, "words"), KREW_TEST_FORMATS="M/d/yyyy|h:mm tt")
            if name == "tts":
                # Never a speaker here: what the voice would say goes into this file.
                env.update(KREW_TEST_SPEECH=os.path.join(self.home, "speech.txt"), KREW_TEST_SPEECH_HOLD=str(3000 * SLOW))
            env.pop("KREW_LANG", None)
            if name == "spanishdoor":
                env["KREW_LANG"] = "es-MX"
            env.update(KREW_TEST_SERVER=f"127.0.0.1:{self.port}", KREW_TEST_PROGRAMS=os.path.join(self.home, "programs"), TZ="Asia/Kolkata")
            if token:
                env["KREW_TOKEN"] = token
            self.second_folder = False
            self.profile = {"saw": False, "account": False, "sizes": {"Login Data": -1, "Bookmarks": -1, "History": -1}}
            watch_stop = threading.Event()
            watcher = None
            if name == "page":
                watcher = threading.Thread(target=self.watch_profile, args=(watch_stop,), daemon=True)
                watcher.start()
            start = time.time()
            try:
                p = subprocess.Popen([app, "--play", os.path.join(self.home, "play")], env=env, stdout=subprocess.PIPE, stderr=open(os.path.join(self.home, "said"), "wb"), text=True, encoding="utf-8")
                if name == "late":
                    threading.Thread(target=self.hold_back, args=(p.pid,), daemon=True).start()
                late = threading.Timer(60 * SLOW, p.kill)
                late.start()
                self.seen = []
                for line in p.stdout:
                    if line.startswith("seen "):
                        self.seen.append(json.loads(line[5:]))
                    if line.strip().isdigit():
                        order = controls[int(line)][1]
                        order() if callable(order) else self.control(order)
                p.wait()
                late.cancel()
            finally:
                watch_stop.set()
                if watcher:
                    watcher.join(timeout=1)
            check(f"{name}: ends well after {time.time() - start:.1f} s", p.returncode == 0, open(f"{self.home}/said").read()[-1500:])
            if again:
                self.past = f"{self.home}/cache/krew/past.json"
                self.kept = (open(self.past, encoding="utf-8").read(), os.stat(self.past).st_mode & 0o777) if os.path.exists(self.past) else ("", 0)
                server.kill()
                server.wait()
                env.pop("KREW_TOKEN", None)  # with the token it kept
                open(f"{self.home}/play", "w").write(script(again, name, slow))
                p = subprocess.run([app, "--play", f"{self.home}/play"], env=env, capture_output=True, text=True, timeout=60 * SLOW)
                check(f"{name}: starts again with nobody there", p.returncode == 0, p.stdout[-600:] + p.stderr[-1500:])
            if second:
                # What was on disk when the first start ended, before the second start changes it.
                self.before_second = {}
                cache = os.path.join(self.home, "cache", "krew")
                if os.path.isdir(cache):
                    for n in os.listdir(cache):
                        if n.endswith(".json"):
                            self.before_second[n] = open(os.path.join(cache, n), encoding="utf-8").read()
                open(f"{self.home}/play", "w").write(script(second, name, slow))
                env.pop("KREW_TOKEN", None)  # with the token it kept
                p = subprocess.run([app, "--play", f"{self.home}/play"], env=env, capture_output=True, text=True, timeout=60 * SLOW)
                check(f"{name}: starts again with Discord there", p.returncode == 0, p.stdout[-600:] + p.stderr[-1500:])
        finally:
            server.kill()
            server.wait()
        self.lines = [json.loads(l) for l in open(self.log)]
        self.called = open(f"{self.home}/called").read().split("\n")[:-1] if os.path.exists(f"{self.home}/called") else []

    def hold_back(self, krew):
        """Sees which folder the browser gets, and on Windows stops the browser as soon as it is there, for HELD_BACK seconds."""
        second = os.path.join(self.home, "cache", "krew", "sign-in-2")
        end, held = time.monotonic() + 60 * SLOW, not WINDOWS
        while time.monotonic() < end and not (self.second_folder and held):
            self.second_folder = self.second_folder or os.path.exists(second)
            if not held and (pid := child_of(krew, os.path.basename(CHROME or ""))):
                held = freeze(pid, HELD_BACK)
            time.sleep(0.02)

    def watch_profile(self, stop):
        """Looks only at whether the browser's temporary profile has an account, and at sizes of its files."""
        base = os.path.join(self.home, "cache", "krew", "sign-in")
        while not stop.is_set():
            prefs = os.path.join(base, "Default", "Preferences")
            if os.path.exists(prefs):
                try:
                    data = json.load(open(prefs, encoding="utf-8"))
                    self.profile["saw"] = True
                    value = data.get("account_info")
                    if (isinstance(value, (list, dict)) and len(value) > 0) or (not isinstance(value, (list, dict)) and value):
                        self.profile["account"] = True
                except (ValueError, OSError):
                    pass
            for name in ("Login Data", "Bookmarks", "History"):
                p = os.path.join(base, "Default", name)
                try:
                    if os.path.exists(p):
                        self.profile["sizes"][name] = max(self.profile["sizes"][name], os.path.getsize(p))
                except OSError:
                    pass
            stop.wait(0.05)

    def control(self, order):
        req = urllib.request.Request(f"http://127.0.0.1:{self.port}/control", json.dumps(order).replace("BASE", f"http://127.0.0.1:{self.port}").encode())
        urllib.request.urlopen(req, timeout=3).read()

    def rest(self, verb, end):
        return [l for l in self.lines if l.get("rest") == verb and l["path"].endswith(end)]


# What Discord sends when the account is put to English: field 12 of the settings, in it 1, in it the name.
SPANISH = os.path.join(os.path.dirname(here), "apps", "krew", "words", "es.txt")
ENGLISH = base64.b64encode(b"\x62\x09\x0a\x07\x0a\x05en-US").decode()


def main():
    out, holding = {}, []

    def day():
        # Comes in at the bottom, writes, is told to wait, edits, reacts, scrolls up, loses the line.
        out["day"] = Run("day", """
            wait 1500
            click 40 105
            wait 1200
            shot 1.png
            type hello from *krew*
            key enter
            wait 700
            type wait for it
            key enter
            wait 1800
            type no
            key enter
            wait 700
            shot 2.png
            key up
            wait 200
            type  indeed
            key enter
            wait 600
            wheel 600 400 -6000
            wait 1000
            wheel 600 400 -6000
            wait 1200
            shot 3.png
            wait 3500
            key ctrl+f
            wait 200
            type number 77
            key enter
            wait 1700
            shot 4.png
            key esc
            wait 100
            key ctrl+k
            wait 300
            type pict
            wait 200
            key enter
            wait 900
            shot 5.png
            key ctrl+k
            wait 300
            type quest
            wait 200
            key enter
            wait 900
            shot 6.png
        """, token="test-token", controls=[(4.0, {"say": "a new one <@1000001>"}), (5.0, {"do": "typing"}), (10.5, {"do": "drop"}), (13.5, {"say": "after the drop"})])

    def acts():
        # Everything that is done to a message, a file, and the places besides servers.
        play = """
            wait 1500
            click 40 105
            wait 1000
            type mine
            key enter
            wait 600
            right 420 690
            wait 400
            shot 1.png
            pick Reply
            wait 300
            type an answer
            shot 2.png
            key enter
            wait 700
            right 420 690
            wait 300
            pick Edit
            wait 300
            type  of mine
            key enter
            wait 600
            move 420 690
            wait 200
            shot 7.png
            right 420 690
            wait 300
            pick Delete
            wait 400
            shot 8.png
            key enter
            wait 700
            shot 9.png
            click 392 743
            wait 200
            pick File
            wait 900
            type with a photo
            key enter
            wait 1500
            shot 3.png
            key ctrl+k
            wait 300
            type ana
            wait 200
            key enter
            wait 800
            type psst
            key enter
            wait 600
            shot 4.png
            key ctrl+k
            wait 300
            type quest
            wait 200
            key enter
            wait 2600
            shot 5.png
            pick How does it work?
            wait 900
            shot 6.png
            key ctrl+k
            wait 300
            type quest
            wait 200
            key enter
            wait 700
            pick New post
            wait 500
            type A new *post*
            key tab
            type with more to it
            wait 100
            shot 10.png
            pick Marks
            wait 300
            pick Help
            wait 300
            key esc
            wait 200
            pick Post
            wait 900
            shot 11.png
        """
        # There it would be the system's own dialog and notification, on the desktop of whoever runs this.
        if WINDOWS:
            play = play.replace("            pick File\n", "")
        out["acts"] = Run("acts", play, token="test-token", controls=[])

    def files():
        # Saves a file that is no picture, twice; what was kept on disk long ago is cleared out meanwhile.
        def old(home):
            os.makedirs(f"{home}/cache/krew/pasted")
            for name, days in (("0" * 32, 40), ("1" * 32, 2), ("notes.txt", 400), ("pasted/picture-1.png", 9), ("pasted/picture-2.png", 1)):
                open(f"{home}/cache/krew/{name}", "w").write("x")
                os.utime(f"{home}/cache/krew/{name}", (time.time() - days * 86400,) * 2)
        out["files"] = Run("files", """
            wait 1500
            click 40 105
            wait 2000
            shot 1.png
            click 560 675
            wait 900
            click 560 675
            wait 900
            shot 2.png
        """, token="test-token", before=old, controls=[(2.6, {"say": "a paper", "with": {"attachments": [
            {"id": "77", "filename": "paper.txt", "size": 2_700_000, "url": "BASE/cdn/attachments/1/9/paper.txt", "proxy_url": "BASE/cdn/attachments/1/9/paper.txt", "content_type": "text/plain"}]}})])

    def phone():
        out["phone"] = Run("phone", """
            wait 9100
            shot 1.png
            wait 2200
            shot 2.png
            wait 3000
            shot 3.png
        """, controls=[(10.8, {"do": "scan"})])

    def captcha():
        out["captcha"] = Run("captcha", """
            wait 6500
            wait 16000
            shot 1.png
        """, controls=[(5.0, {"do": "captcha"})])

    def person():
        # Discord wants to know that a person is there, and does not take the first answer. The code is scanned once.
        out["person"] = Run("person", """
            wait 8200
            shot 1.png
            wait 18000
            shot 2.png
        """, controls=[(5.0, {"do": "person"})])

    def page():
        out["page"] = Run("page", """
            wait 800
            click 850 510
            wait 900
            shot 1.png
            wait 2400
            shot 3.png
            wait 6000
            shot 2.png
            click 40 105
            wait 1300
            shot 4.png
        """)

    def late():
        # The browser is held back for longer than Krew once waited, the first script of the page is lost, and the folder of an earlier
        # browser cannot be taken away. All the while the page at the door says what is happening.
        def held(home):
            folder = os.path.join(home, "cache", "krew", "sign-in", "held")
            os.makedirs(folder)
            file = open(os.path.join(folder, "open"), "w")
            if WINDOWS: holding.append(file)            # nobody may take away what is open
            else: file.close(); os.chmod(folder, 0o500)
        out["late"] = Run("late", "\nwait 800\nclick 850 510\n" + "wait 200\ndoor\n" * 20 + "shot 1.png\n" + "wait 200\ndoor\n" * int(180 / SLOW) + "shot 2.png\n", before=held)
        for file in holding: file.close()
        if not WINDOWS: os.chmod(os.path.join(out["late"].home, "cache", "krew", "sign-in", "held"), 0o700)

    def quits():
        out["quits"] = Run("quits", """
            wait 800
            click 850 510
            wait 14000
            shot 1.png
        """)

    def left():
        # Goes back while the page is open; then the window is closed from outside.
        def shut():
            for p in browsers("left"):
                try: os.kill(p, signal.SIGTERM if WINDOWS else signal.SIGKILL)
                except (ProcessLookupError, PermissionError, OSError): pass
        out["left"] = Run("left", """
            wait 800
            click 850 510
            wait 2500
            click 850 510
            wait 2500
            shot 1.png
            click 850 510
            wait 4600
            shot 2.png
        """, controls=[(8.5, shut)])

    def bot():
        # Comes in with a bot's token typed at the door, and is first refused what its owner has not allowed.
        out["bot"] = Run("bot", """
            wait 800
            click 380 581
            type Bot test-token
            wait 200
            shot 1.png
            key enter
            wait 2500
            shot 2.png
            click 36 105
            wait 1500
            shot 3.png
            type hello from a bot
            key enter
            wait 1000
            shot 4.png
        """)

    def gone():
        # Discord ends the account's sign-in while Krew is open; the next request is told 401.
        out["gone"] = Run("gone", """
            wait 1500
            click 40 105
            wait 1300
            shot 1.png
            key ctrl+k
            wait 300
            type pict
            wait 200
            key enter
            wait 1800
            shot 2.png
        """, token="test-token", controls=[(3.0, {"do": "revoke"})])

    def plays():
        # What goes along with words: a poll, a GIF, a sticker, a forward; a mute; a search with filters.
        out["plays"] = Run("plays", """
            wait 1500
            click 40 105
            wait 1000
            click 392 743
            wait 200
            pick Poll
            wait 300
            type Tea or coffee?
            key tab
            type Tea
            key tab
            type Coffee
            wait 100
            shot 1.png
            pick Send
            wait 700
            shot 2.png
            click 850 743
            wait 500
            type cat
            wait 900
            shot 3.png
            pick a cat
            wait 700
            click 888 743
            wait 600
            pick Wave
            wait 700
            shot 4.png
            more message number 119
            wait 300
            pick Forward
            wait 400
            type ana
            wait 200
            pick Ana
            wait 200
            shot 5.png
            pick Send
            wait 700
            right 150 92
            wait 300
            pick Mute
            wait 300
            pick For an hour
            wait 500
            key ctrl+f
            wait 200
            type from:ana before:2030-01-01 number
            key enter
            wait 700
            shot 6.png
        """, token="test-token")

    def voice():
        # A voice message is recorded from the made-up microphone, sent, and its temporary file removed.
        def before(home):
            os.makedirs(os.path.join(home, "config", "krew"), exist_ok=True)
            heard = os.path.join(home, "heard.f32")
            open(heard, "wb").close()
            json.dump({"notify": False, "ears": {"input": "tone:440", "output": "raw:" + heard, "gate": 1, "clean": False, "echo": False}},
                      open(os.path.join(home, "config", "krew", "prefs.json"), "w"))
        out["voice"] = Run("voice", """
            wait 1500
            click 40 105
            wait 2000
            shot 1.png
            click 812 743
            wait 1900
            shot 2.png
            click 927 743
            wait 1900
            shot 3.png
        """, token="test-token", before=before)

    def pictures():
        # A GIF of the search, one sent as a file, and a picture: they play, open, and can be copied and saved.
        cat = {"type": "gifv", "url": "https://tenor.com/view/a-cat-1", "provider": {"name": "Tenor"}, "thumbnail": {"url": "BASE/cdn/attachments/cat.png", "proxy_url": "BASE/cdn/attachments/cat.png", "width": 320, "height": 200},
               "video": {"url": "BASE/cdn/clips/cat.mp4", "proxy_url": "BASE/cdn/clips/cat.mp4", "width": 320, "height": 200}}
        gif = {"id": "78", "filename": "long.gif", "size": 1234, "width": 320, "height": 200, "content_type": "image/gif", "url": "BASE/cdn/attachments/1/78/long.gif?ex=1", "proxy_url": "BASE/cdn/attachments/1/78/long.gif?ex=1"}
        play = """
            wait 1500
            click 40 105
            wait 1000
            click 160 123
            wait 3500
            shot 1.png
            wait 1000
            shot 2.png
            right 620 600
            wait 300
            shot 3.png
            pick Copy image
            wait 700
            click 620 390
            wait 1500
            shot 4.png
            right 620 380
            wait 300
            shot 5.png
            pick Copy image
            wait 700
            shot 6.png
            right 620 380
            wait 200
            pick Save
            wait 700
            right 620 380
            wait 200
            key esc
            wait 200
            shot 7.png
            key esc
            wait 300
            shot 8.png
        """
        if WINDOWS:
            # Leave the owner's clipboard alone: close the menus instead of copying.
            play = play.replace("pick Copy image", "key esc")
        out["pictures"] = Run("pictures", play, token="test-token", controls=[(1.8, {"say": "https://tenor.com/view/a-cat-1", "in": "2002", "with": {"embeds": [cat]}}), (2.1, {"say": "", "in": "2002", "with": {"attachments": [gif]}})])

    def bots():
        # A bot's command, told what with a suggestion of its own; its button, form and list.
        out["bots"] = Run("bots", """
            wait 1500
            click 40 105
            wait 900
            type /
            wait 700
            type as
            wait 300
            shot 1.png
            key enter
            wait 400
            type dril
            wait 900
            shot 2.png
            pick who has
            wait 200
            pick times
            type 3
            pick Run
            wait 900
            shot 3.png
            pick Say more
            wait 700
            type a good one
            wait 100
            shot 4.png
            pick Send
            wait 700
            pick Which one
            wait 400
            pick Hammer
            pick Drill
            wait 100
            shot 5.png
            pick Choose
            wait 900
            shot 6.png
            pick Fail
            wait 600
            shot 7.png
        """, token="test-token")

    def keeper():
        # Running a server: a channel, a role, an invitation, a ban with a reason; then a server of one's own.
        out["keeper"] = Run("keeper", """
            wait 1500
            click 40 105
            wait 900
            click 130 30
            wait 300
            pick New channel
            wait 400
            type workshop
            pick Create
            wait 900
            shot 1.png
            click 130 30
            wait 300
            pick Server
            wait 300
            pick Roles
            wait 300
            pick Hosts
            wait 400
            pick Manage channels
            wait 200
            shot 2.png
            pick Save
            wait 700
            key esc
            wait 200
            right 1100 272
            wait 300
            shot 3.png
            pick In this server
            wait 300
            pick Ban
            wait 400
            pick Reason
            type too loud
            pick Ban
            wait 600
            click 130 30
            wait 300
            pick Invite
            wait 400
            pick Make a link
            wait 700
            shot 4.png
            key esc
            wait 200
            click 36 160
            wait 300
            pick Make a server
            wait 400
            key ctrl+a
            type Shed
            pick Create
            wait 1000
            shot 5.png
        """, token="test-token")

    def names():
        # Rests on a reaction, adds one's own, lists everyone; a second start without Discord shows the page as it was, and signing out leaves nothing.
        out["names"] = Run("names", """
            wait 1500
            click 40 105
            wait 1800
            move 440 700
            wait 900
            shot 1.png
            right 440 700
            wait 600
            shot 2.png
            key esc
            wait 1800
        """, token="test-token", controls=[(2.4, {"say": "<@1000001> look at this", "with": {"reactions": [{"count": 2, "me": False, "emoji": {"id": None, "name": "\U0001f44d"}}]}})], again="""
            wait 300
            shot 3.png
            key ctrl+,
            wait 400
            click 300 702
            wait 400
            key enter
            wait 700
            shot 4.png
        """)

    def shaky():
        # Discord ends every connection right away.
        out["shaky"] = Run("shaky", "wait 14000", token="test-token", controls=[(1.5 + i / 2, {"do": "drop"}) for i in range(24)], slow=1)

    def wrong():
        def stale(home):
            os.makedirs(f"{home}/cache/krew/sign-in/Default", exist_ok=True)
            open(f"{home}/cache/krew/sign-in/Default/Preferences", "w").write("{}")
        out["wrong"] = Run("wrong", "wait 2000\nshot 1.png", token="not-a-token", before=stale)

    only = sys.argv[3:]
    def stickers():
        # The three kinds: a vector animation, a moving PNG and a still one; then the mouse goes for a message's tools.
        kinds = os.environ.get("FAKE_KINDS") or "803:3,802:2,801:1"
        items = [{"id": k.split(":")[0], "name": "Wave", "format_type": int(k.split(":")[1])} for k in kinds.split(",")]
        out["stickers"] = Run("stickers", """
            wait 1500
            click 40 105
            wait 4000
            shot 1.png
            wait 700
            shot 2.png
            move 700 690
            move 890 688
            move 900 300
            click 888 743
            wait 900
            shot 3.png
        """, token="test-token", controls=[(4.0, {"event": "MESSAGE_CREATE", "d": {
            "id": str(int((time.time() * 1000 - 1420070400000)) << 22), "channel_id": "2001", "guild_id": "2000", "type": 0, "content": "", "author": {"id": "12", "username": "ben", "global_name": "Ben"},
            "attachments": [], "embeds": [], "mentions": [], "mention_roles": [], "mention_everyone": False, "pinned": False, "timestamp": "2026-12-23T12:00:00.000000+00:00", "edited_timestamp": None,
            "sticker_items": items}})])

    def chain():
        # Ana answers something old; the chain fetches it, two answers go out from beside the chat, the second without a ping. Then the server of the language itself.
        role = lambda g: {"id": g, "name": "@everyone", "permissions": str(1 << 10 | 1 << 11 | 1 << 16), "position": 0, "color": 0, "hoist": False, "mentionable": False}
        out["chain"] = Run("chain", """
            wait 1500
            click 40 105
            wait 2200
            more is that so
            wait 300
            pick Open chain
            wait 1300
            shot 1.png
            type it is
            key enter
            wait 700
            click 1184 687
            wait 200
            type quietly now
            key enter
            wait 700
            shot 2.png
            key esc
            wait 400
            shot 3.png
            click 40 105
            wait 900
            shot 4.png
        """, token="test-token", controls=[
            (2.2, {"event": "GUILD_UPDATE", "d": {"id": "2000", "name": "Test Hall", "icon": "i1", "banner": "hall1", "owner_id": "1000002", "roles": [role("2000")]}}),
            (2.4, {"say": "is that so", "to_old": "the moon is far away"}),
            (2.6, {"event": "GUILD_CREATE", "d": {"id": "1585068616708128942", "name": "Blood", "icon": None, "banner": "red1", "owner_id": "1000002", "member_count": 2, "roles": [role("1585068616708128942")],
                                                  "channels": [{"id": "5001", "type": 0, "name": "compiler", "position": 0, "permission_overwrites": [], "last_message_id": None}],
                                                  "members": [{"user": {"id": "1000001", "username": "me", "global_name": "Me", "discriminator": "0", "avatar": None}, "roles": []}], "emojis": [], "presences": [], "voice_states": [], "threads": []}})])

    def noticed():
        # The desktop's own notice is clicked: the message opens.
        out["noticed"] = Run("noticed", "wait 1500\nclick 40 105\nwait 500\nblur\nwait 4500\nshot 1.png", token="test-token", controls=[(3.5, {"say": "open me", "in": "3001"})])

    def board():
        # The soundboard's shelf: sounds with their emoji, a favourite by right click that stands first, the track at its top; the track in the settings and in the headphones menu.
        out["board"] = Run("board", """
            wait 1500
            click 40 105
            wait 1000
            do sounds
            wait 1500
            shot 1.png
            right 600 287
            wait 500
            shot 2.png
            click 455 287
            wait 700
            shot 3.png
            key esc
            wait 300
            key ctrl+,
            wait 800
            pick Voice and video
            wait 500
            wheel 700 400 400
            wait 300
            wheel 700 400 400
            wait 500
            shot 4.png
            pick How loud the
            wait 500
            shot 5.png
            key esc
            wait 300
            click 299 763
            wait 500
            shot 6.png
            pick Soundboard
            wait 300
            key esc
            wait 300
        """, token="test-token")

    def calls():
        # A click on a voice channel joins it; a second click only opens it; walking by keys never joins; Alt+Left goes back.
        out["calls"] = Run("calls", """
            wait 1800
            click 40 105
            wait 1000
            key alt+up
            wait 500
            click 130 190
            wait 1200
            click 130 190
            wait 600
            key alt+left
            wait 600
            key alt+right
            wait 500
        """, token="test-token")

    def forum():
        # A forum as Discord has it, also when it says "try again", sends an empty page, refuses, or asks to slow down.
        out["forum"] = Run("forum", """
            wait 1500
            click 40 105
            wait 900
            seen
            key ctrl+k
            wait 300
            type quest
            wait 200
            key enter
            wait 2600
            shot 1.png
            seen
            wheel 700 500 6000
            wait 900
            seen
            pick Newest
            wait 300
            pick Last active
            wait 700
            type part 3
            wait 60
            seen
            wait 2200
            seen
            shot 2.png
            key esc
            wait 900
            seen
            type defect
            wait 1100
            seen
            key esc
            wait 700
            type hollow
            wait 1200
            seen
            shot 3.png
            pick Show all posts
            wait 700
            type not for you
            wait 1100
            seen
            shot 4.png
            key esc
            wait 700
            pick Bug
            wait 700
            pick Newest
            wait 900
            seen
            shot 5.png
            key ctrl+f
            wait 100
            key down
            wait 60
            key down
            wait 60
            seen
            key enter
            wait 900
            key alt+left
            wait 900
            seen
            shot 6.png
        """, token="test-token")

    def beside():
        # A post beside its forum: opened by a click, written in, the edge pulled, another one, closed by Escape, and the way back.
        out["beside"] = Run("beside", """
            window 1920 1080
            wait 1500
            click 40 105
            wait 900
            key ctrl+k
            wait 300
            type quest
            wait 200
            key enter
            wait 2600
            pick Bug
            wait 900
            wheel 700 700 300
            wait 700
            seen
            shot 1.png
            pick How does it work?
            wait 1300
            seen
            shot 2.png
            type written beside it
            key enter
            wait 900
            shot 3.png
            type a draft that stays
            wait 200
            key ctrl+f
            wait 200
            key down
            wait 100
            key enter
            wait 1300
            seen
            pick How does it work?
            wait 1300
            shot 4.png
            down 1253 500
            wait 100
            move 1040 500
            wait 100
            up 1040 500
            wait 600
            shot 5.png
            seen
            key esc
            wait 900
            seen
            shot 6.png
            key alt+left
            wait 900
            seen
            key alt+right
            wait 600
            key alt+right
            wait 900
            pick Open whole
            wait 700
            seen
            shot 7.png
        """, token="test-token")

    def strand():
        # A thread beside its channel: opened under its message, both written in, answered, reacted to and deleted in, the way back.
        out["strand"] = Run("strand", """
            window 1920 1080
            wait 1500
            click 40 105
            wait 1300
            seen
            shot 1.png
            pick Release notes
            wait 1300
            seen
            shot 2.png
            type said in the strand
            key enter
            wait 700
            type a draft for the strand
            wait 200
            pick message number 119
            wait 300
            type said in the hall
            key enter
            wait 700
            type a draft for the hall
            wait 300
            seen
            shot 3.png
            more Reply 2 to
            wait 400
            pick Reply
            wait 400
            type , answered
            key enter
            wait 800
            seen
            more said in the hall
            wait 400
            pick Delete
            wait 400
            key enter
            wait 700
            seen
            shot 4.png
            wait 1500
            shot 5.png
            pick Pins of the post
            wait 700
            pick Pins of the post
            wait 500
            down 1253 500
            wait 100
            move 1040 500
            wait 100
            up 1040 500
            wait 500
            seen
            key esc
            wait 700
            seen
            shot 6.png
            key alt+right
            wait 900
            seen
            pick Open whole
            wait 700
            seen
            shot 7.png
            key alt+left
            wait 900
            seen
        """, token="test-token", controls=[(10.2, {"say": "ana in the hall"}), (10.4, {"say": "ana in the strand", "in": "strand"})])

    def found():
        # The search in what was written, from a forum, a channel and a private chat; and going to posts, people and settings by name.
        out["found"] = Run("found", """
            wait 1500
            click 40 105
            wait 900
            key ctrl+k
            wait 300
            type quest
            wait 200
            key enter
            wait 2200
            pick Search messages
            wait 500
            type from:ana reply
            wait 100
            key enter
            wait 2600
            found
            shot 1.png
            pick In this channel
            wait 900
            found
            pick From Ana 🌱
            wait 900
            found
            shot 2.png
            pick First found
            wait 1200
            found
            shot 3.png
            key esc
            wait 300
            key ctrl+k
            wait 300
            type last year
            wait 1300
            found
            shot 4.png
            key enter
            wait 900
            key ctrl+k
            wait 300
            type noise
            wait 700
            found
            key enter
            wait 900
            shot 5.png
            key esc
            wait 300
            key ctrl+k
            wait 300
            type @ana
            wait 300
            key enter
            wait 900
            key ctrl+f
            wait 300
            type hi
            key enter
            wait 900
            found
            shot 6.png
            key back
            key back
            type not for you
            key enter
            wait 900
            found
            key esc
            wait 300
        """, token="test-token")

    def inbox():
        # Mentions by the gateway and from the endpoint, unread previews only when looked at, mark all, go to one, put one away.
        out["inbox"] = Run("inbox", """
            wait 1500
            click 40 105
            wait 1000
            key ctrl+i
            wait 900
            pick Unread
            wait 200
            do inbox look 2001
            wait 700
            pick Mentions
            wait 200
            pick Mention 0
            wait 600
            key ctrl+i
            wait 300
            pick Unread
            wait 200
            shot inbox-unread.png
            pick Mark all as read
            wait 500
            pick Mentions
            wait 200
            shot inbox-mentions.png
            pick Put away 0
            wait 600
        """, token="test-token", controls=[(3.0, {"say": "elsewhere <@1000001>", "in": "2002", "with": {"mentions": [{"id": "1000001", "username": "me", "global_name": "Me"}]}}), (2.0, {"say": "first <@1000001>", "with": {"mentions": [{"id": "1000001", "username": "me", "global_name": "Me"}]}}),
                                           (4.1, {"say": "second <@1000001>", "with": {"mentions": [{"id": "1000001", "username": "me", "global_name": "Me"}]}})])

    def unread():
        # Where one left off when the unread stretch is older than what is loaded: asks after the read mark, goes to the first when asked to, and Escape goes back down.
        out["unread"] = Run("unread", """
            wait 1600
            click 40 105
            wait 1600
            shot unread-bar.png
            pick Jump to new
            wait 1200
            key esc
            wait 900
        """, token="test-token")

    def uploads():
        # Two files with a new name, a description, a spoiler mark and a new order; a too large one is not sent at all.
        if WINDOWS:
            return skip("uploads", "the files are chosen in the system's own dialog here")
        out["uploads"] = Run("uploads", """
            wait 1800
            click 40 105
            wait 1000
            click 392 743
            wait 250
            pick File
            wait 900
            pick Edit card 0
            wait 300
            key ctrl+a
            type cat.bin
            pick Description
            wait 100
            type hello
            pick Keep
            wait 300
            pick Cover card 1
            wait 200
            shot uploads-cards.png
            drag 597 699 400 699
            wait 300
            type two files
            key enter
            wait 1800
        """, token="test-token", make_files=[("one.bin", 40), ("two.bin", 60)])
        out["uploadbig"] = Run("uploadbig", """
            wait 1800
            click 40 105
            wait 1000
            click 392 743
            wait 250
            pick File
            wait 900
            type too big
            key enter
            wait 1200
        """, token="test-token", make_files=[("big.bin", 25_000_000)])

    def drafts():
        # What was written comes back after another channel, and what was left is on disk at the end.
        out["drafts"] = Run("drafts", """
            wait 1800
            click 40 105
            wait 1200
            type a draft kept
            key ctrl+k
            wait 300
            type pictures
            wait 200
            key enter
            wait 900
            key ctrl+k
            wait 300
            type general
            wait 200
            key enter
            wait 900
            key enter
            wait 900
            type left for later
            key ctrl+k
            wait 300
            type pictures
            wait 200
            key enter
            wait 1200
        """, token="test-token")

    def unkept():
        # Neither the settings nor the drafts can be written: a file stands where their folders go. It is said once. When the way is
        # free they are written by themselves, before the program ends.
        spots = {}
        def bar(home):
            for top in ("config", "cache"):
                os.makedirs(os.path.join(home, top), exist_ok=True)
                spots[top] = os.path.join(home, top, "krew")
                open(spots[top], "w").close()
        def free():
            for at in spots.values(): os.remove(at)
        def look():
            seen["there"] = [os.path.exists(os.path.join(spots[t], n)) for t, n in (("config", "prefs.json"), ("cache", "drafts.json"), ("cache", "past.json"))]
        seen = {"there": []}
        out["unkept"] = Run("unkept", """
            wait 1500
            click 40 105
            wait 1200
            type half a thought
            wait 3500
            shot 1.png
            wait 40500
            shot 2.png
        """, token="test-token", before=bar, controls=[(7.0, free), (46.0, look)], slow=1)
        out["unkept"].there = seen["there"]

    def unsent():
        # A message still on its way at Quit stands failed at the next start, and goes again with the same nonce.
        out["unsent"] = Run("unsent", """
            wait 1800
            click 40 105
            wait 1200
            type held at the door
            key enter
            wait 400
        """, token="test-token", second="""
            wait 1500
            key esc
            wait 400
            pick Try again
            wait 1800
        """)
        # A short text that arrives within two seconds is waited for, and is not kept.
        out["unsentfast"] = Run("unsentfast", """
            wait 1800
            click 40 105
            wait 1200
            type slow answer
            key enter
            wait 50
        """, token="test-token")

    def tts():
        # /tts written here goes as words marked to be read aloud and is read here once; Ana's waits behind it, shows the speaker,
        # and a click on that ends it. What the voice says goes into a file, and each takes three seconds.
        out["tts"] = Run("tts", """
            wait 1800
            click 40 105
            wait 1200
            type /
            wait 400
            shot 1.png
            key enter
            wait 300
            shot 2.png
            type hello there
            wait 200
            shot 3.png
            key enter
            wait 700
            type plain words
            key enter
            wait 3200
            shot 4.png
            click 416 698
            wait 500
            move 700 200
            wait 200
            shot 5.png
            wait 1800
        """, token="test-token", controls=[(6.0, {"say": "read **this** please", "with": {"tts": True}}),
                                            (9.6, {"say": "from pictures", "in": "2002", "with": {"tts": True}})])

    def favs():
        # Favourites read from proto 2; a change keeps unknown bytes, is refused once as stale, then read anew and sent with the newer version.
        out["favs"] = Run("favs", """
            wait 1800
            click 40 105
            wait 800
            do fav emoji skull
            wait 2200
        """, token="test-token")

    def filmed():
        # Beside a program for streaming the notifications say nothing, and after it they do again; larger and closer; the word about a version.
        home = os.path.join(work.name, "filmed")
        out["filmed"] = Run("filmed", """
            wait 1800
            click 40 105
            wait 700
            blur
            shot 1.png
            key ctrl+=
            key ctrl++
            key ctrl++
            key ctrl+-
            wait 400
            key ctrl+0
            key ctrl++
            wait 600
            shot 2.png
            key ctrl+0
            wait 300
            key ctrl++
            wait 14500
            shot 3.png
            wait 2500
            key ctrl+,
            wait 400
            pick Messages close
            wait 600
        """, token="test-token", before=lambda _: open(os.path.join(home, "programs"), "w").write("explorer.exe\nobs64.exe\n"),
            controls=([] if WINDOWS else [(3.2, {"say": "the first secret", "in": "3001"}), (19.0, {"say": "the second secret", "in": "3001"})]) + [(4.0, lambda: open(os.path.join(home, "programs"), "w").write("explorer.exe\n"))], again="""
            wait 1500
            shot 4.png
        """)

    def daily():
        # A private chat that waits stands above the servers; its menu names a friend anew and blocks only after a question; one key reads a server.
        out["daily"] = Run("daily", """
            wait 1200
            click 40 105
            wait 300
            shot 0.png
            wait 700
            move 700 300
            wait 200
            shot 1.png
            move 36 95
            wait 400
            shot 2.png
            click 36 95
            wait 900
            shot 3.png
            click 36 34
            wait 500
            click 160 88
            wait 500
            right 170 170
            wait 400
            pick What you call
            wait 400
            key ctrl+a
            type Sprout
            wait 100
            pick Save
            wait 900
            shot 4.png
            click 700 102
            wait 200
            type sprou
            wait 400
            shot 5.png
            key enter
            wait 700
            click 36 34
            wait 500
            right 170 170
            wait 400
            pick Block
            wait 400
            shot 6.png
            key esc
            wait 300
            right 170 170
            wait 400
            pick Block
            wait 300
            key enter
            wait 700
            click 40 105
            wait 900
            key ctrl+k
            wait 200
            type pict
            wait 200
            key enter
            wait 900
            key shift+esc
            wait 700
            key ctrl+alt+up
            wait 500
            shot 7.png
        """, token="test-token", controls=[(1.8, {"say": "psst, look", "in": "3001"}), (14.5, {"say": "to all"})])

    def peeps():
        # Two show their screens in a call one is not in: the mouse on them asks for a small picture, of one there is none.
        seat = lambda who: {"event": "VOICE_STATE_UPDATE", "d": {"guild_id": "2000", "channel_id": "2004", "user_id": who, "session_id": "s" + who, "self_stream": True, "self_mute": False, "self_deaf": False}}
        out["peeps"] = Run("peeps", """
            wait 1500
            click 40 105
            wait 1800
            shot 1.png
            move 220 219
            wait 100
            move 222 221
            wait 1200
            shot 2.png
            move 220 251
            wait 100
            move 222 253
            wait 900
            shot 3.png
            move 700 500
            wait 500
            shot 4.png
        """, token="test-token", controls=[(2.0, seat("1000002")), (2.4, seat("1000003"))])

    def spells():
        # A checker made up for the test marks two words; one is put right, one learnt. Dates as in the United States.
        def before(home):
            with open(os.path.join(home, "words"), "w") as f:
                f.write("wrogn=wrong,grown\nteh=the\nAna=Anna\n")
        out["spells"] = Run("spells", """
            wait 1500
            click 40 105
            wait 1200
            shot 0.png
            type hola wrogn teh Ana jajaja
            key space
            wait 60
            shot 1.png
            wait 700
            shot 2.png
            right 474 745
            wait 400
            shot 3.png
            pick wrong
            wait 300
            right 510 745
            wait 400
            pick Add to
            wait 700
            shot 4.png
            key enter
            wait 700
            key shift+up
            wait 200
            key shift+up
            wait 300
            shot 5.png
            type so it is
            key enter
            wait 700
        """, token="test-token", before=before)

    def spanish():
        # Discord says es-419: every page, menu, shelf and refusal is Spanish; the setting makes it English at once, and back; then Discord says English.
        out["spanish"] = Run("spanish", """
            wait 1500
            click 40 105
            wait 1200
            shot 1.png
            key ctrl+,
            wait 400
            texts
            do page 0
            wait 300
            shot 2.png
            pick Idioma
            wait 300
            shot 3.png
            pick English
            wait 300
            texts
            shot 4.png
            pick Language
            wait 300
            pick Like Discord
            wait 300
            texts
            do page 1
            texts
            do page 2
            texts
            do page 3
            texts
            do page 4
            texts
            do page 5
            texts
            do page 6
            wait 200
            texts
            key esc
            wait 300
            right 700 500
            wait 300
            texts
            shot 5.png
            key esc
            wait 200
            right 40 105
            wait 300
            texts
            key esc
            wait 200
            key ctrl+k
            wait 200
            type microfono
            wait 200
            found
            shot 6.png
            key esc
            wait 3000
            key ctrl+,
            wait 300
            texts
        """, token="test-token", controls=[(9.6, {"event": "USER_SETTINGS_PROTO_UPDATE", "d": {"partial": True, "settings": {"type": 1, "proto": ENGLISH}}})])
        out["spanishdoor"] = Run("spanishdoor", """
            wait 900
            door
            shot 1.png
            texts
        """)

    def rail():
        # Ana writes in private and her face comes up over the servers; the first server is pulled under the second; then her face is clicked.
        out["rail"] = Run("rail", """
            wait 1500
            click 40 105
            wait 2600
            shot 1.png
            click 385 325
            wait 500
            shot 4.png
            key esc
            click 1000 256
            wait 500
            shot 5.png
            key esc
            click 120 763
            wait 500
            shot 6.png
            key esc
            wait 200
            down 36 155
            move 38 175
            move 40 232
            wait 300
            shot 2.png
            up 40 232
            wait 900
            click 36 90
            wait 1500
            shot 3.png
        """, token="test-token", controls=[
            (2.2, {"event": "GUILD_CREATE", "d": {"id": "6000", "name": "Side Hall", "icon": None, "owner_id": "1000002", "member_count": 1,
                                                  "roles": [{"id": "6000", "name": "@everyone", "permissions": str(1 << 10 | 1 << 11 | 1 << 16), "position": 0, "color": 0, "hoist": False, "mentionable": False}],
                                                  "channels": [{"id": "6001", "type": 0, "name": "corner", "position": 0, "permission_overwrites": [], "last_message_id": None}],
                                                  "members": [{"user": {"id": "1000001", "username": "me", "global_name": "Me", "discriminator": "0", "avatar": None}, "roles": []}], "emojis": [], "presences": [], "voice_states": [], "threads": []}}),
            (2.8, {"say": "are you there", "in": "3001"})])

    def newest():
        # Whether there is a newer Krew: asked at the start, and again at once with the button in the settings.
        out["newest"] = Run("newest", """
            wait 2500
            key ctrl+,
            wait 700
            pick About
            wait 400
            pick Check for updates
            wait 1500
            shot 1.png
        """, token="test-token")

    def shift():
        # In a server of one's own a channel goes under another category, where the rights are others, and takes them over. Then that
        # category goes over the first.
        out["shift"] = Run("shift", """
            wait 3200
            click 36 105
            wait 1200
            shot 1.png
            down 150 157
            move 152 172
            move 160 270
            wait 300
            shot 2.png
            up 160 270
            wait 700
            shot 3.png
            key enter
            wait 1000
            shot 4.png
            down 120 197
            move 122 180
            move 124 112
            wait 300
            shot 5.png
            up 124 112
            wait 900
            shot 6.png
        """, token="test-token", controls=[
            (2.2, {"event": "GUILD_CREATE", "d": {"id": "6000", "name": "Own Hall", "icon": None, "owner_id": "1000001", "member_count": 1,
                                                  "roles": [{"id": "6000", "name": "@everyone", "permissions": str(1 << 10 | 1 << 11 | 1 << 16), "position": 0, "color": 0, "hoist": False, "mentionable": False}],
                                                  "channels": [{"id": i, "type": t, "name": n, "position": p, "parent_id": u, "permission_overwrites": o, "last_message_id": None} for i, t, n, p, u, o in (
                                                      ("6001", 0, "corner", 0, None, []), ("6010", 4, "Rooms", 0, None, []), ("6011", 0, "smile", 1, "6010", []), ("6012", 0, "plain", 2, "6010", []),
                                                      ("6020", 4, "Quiet", 1, None, [{"id": "6000", "type": 0, "allow": "0", "deny": "1024"}]), ("6021", 0, "attic", 3, "6020", []))],
                                                  "members": [{"user": {"id": "1000001", "username": "me", "global_name": "Me", "discriminator": "0", "avatar": None}, "roles": []}], "emojis": [], "presences": [], "voice_states": [], "threads": []}})])

    all_ = [threading.Thread(target=f) for f in (spanish, daily, peeps, spells, filmed, shaky, day, acts, files, phone, page, left, late, quits, captcha, person, wrong, bot, gone, plays, pictures, bots, keeper, stickers, names, chain, noticed, forum, found, beside, strand, calls, inbox, unread, uploads, drafts, unkept, unsent, tts, favs, board, rail, shift, newest)]
    if only: all_ = [threading.Thread(target=locals()[n]) for n in only]
    # A slow machine is not given everything at once.
    # On Windows without a graphics card one run alone keeps every core busy with drawing, for --play draws without a pause; a browser
    # beside two of them took 30 s to show its page.
    few = len(all_) if SLOW == 1 else 1 if WINDOWS else 2
    for i in range(0, len(all_), few):
        for t in all_[i:i + few]: t.start()
        for t in all_[i:i + few]: t.join()

    if "day" in out:
        d = out["day"]
        ops = [l["gateway"] for l in d.lines if "gateway" in l]
        first = next((l["d"] for l in d.lines if l.get("gateway") == 2), {})
        pr = first.get("properties", {})
        check("comes to the gateway as the web client", pr.get("browser") == "Chrome" and pr.get("client_build_number") == 700444 and first.get("capabilities") == 4605
              and "launch_signature" not in pr and pr.get("is_fast_connect") is True and first.get("presence", {}).get("status") == "unknown", first)
        calls = [l for l in d.lines if "call" in l]
        check("opens the gateway as the page does", calls and all(l["call"] == [calls[0]["call"][0]] and l["call"][0].startswith("Mozilla/5.0") and l["origin"] == "https://discord.com"
              and l["query"] == "encoding=json&v=9&compress=zlib-stream" for l in calls), calls)
        asked = [l for l in d.lines if "rest" in l]
        def browser_like(l):
            p = l["props"] or {}
            return (len(l["agents"]) == 1 and l["agents"][0].startswith("Mozilla/5.0") and "blood" not in l["agents"][0] and p.get("client_build_number") == 700444
                    and p.get("client_app_state") == "focused" and p.get("launch_signature") and "Sec-Fetch-Mode" in l["heads"] and (l["origin"] == "https://discord.com") == (l["rest"] != "GET"))
        check("asks as Discord's page does", asked and all(map(browser_like, asked)), [l for l in asked if not browser_like(l)][:2])
        check("sends back the cookies Discord set", asked[0]["cookie"] is None and all(l["cookie"] == "__dcfduid=d1" for l in asked[3:]), [l["cookie"] for l in asked][:6])
        check("one launch, one set of numbers", len({l["props"]["client_launch_id"] for l in asked}) == 1, {l["props"]["client_launch_id"] for l in asked})
        check("takes the token Discord gives in place of the old one", asked[-1]["auth"] == "test-token-2" and [l["d"]["token"] for l in d.lines if l.get("gateway") == 6] == ["test-token-2"]
              and open(f"{d.home}/config/krew/token").read() == "test-token-2", [l["auth"] for l in asked][-3:])
        check("keeps the line alive", ops.count(1) >= 5, ops)
        check("picks the session up after a drop", ops.count(2) == 1 and ops.count(6) == 1, ops)
        check("asks for the people of the server", 14 in ops, ops)
        check("and again after a drop", 6 in ops and 14 in ops[ops.index(6):], ops)
        sent = [l["body"] for l in d.rest("POST", "/channels/2001/messages")]
        texts = [b["content"] for b in sent]
        check("sends", texts[:1] == ["hello from *krew*"], texts)
        check("every message carries a mark of its own", all(b.get("nonce") for b in sent), sent)
        check("sends again when told to wait", texts.count("wait for it") == 2, texts)
        check("does not repeat what was refused", texts.count("no") == 1, texts)
        edits = [l["body"]["content"] for l in d.rest("PATCH", "") if "/messages/" in l["path"]]
        check("changes the last own message", edits == ["wait for it indeed"], edits)
        pages = [l["query"] for l in d.rest("GET", "/channels/2001/messages")]
        check("fetches older messages by scrolling", sum("before=" in q for q in pages) >= 2, pages)
        check("asks for no page twice", len(pages) == len(set(pages)) or pages.count("limit=50") <= 2 and len(set(pages)) >= len(pages) - 1, pages)
        check("tells what was read", len([l for l in d.lines if l.get("path", "").endswith("/ack")]) >= 1)
        check("tells that it is typing, but seldom", 1 <= len(d.rest("POST", "/typing")) <= 4, len(d.rest("POST", "/typing")))
        found = [l["query"] for l in d.lines if l.get("path", "").endswith("/messages/search")]
        check("searches, again while Discord is still sorting", len(found) == 2 and found[0] == found[1] and "content=number%2077" in found[0], found)
        art = [l for l in d.lines if "cdn" in l]
        check("fetches pictures without the token", art and all(l["auth"] is None for l in art), art[:3])
        check("fetches the picture of a server's tag", [l["cdn"] for l in art if "badge" in l["cdn"]] == ["/cdn/guild-tag-badges/2000/b1.png"], sorted(l["cdn"] for l in art))
        check("fetches each picture once", len({(l["cdn"], l["query"]) for l in art}) == len(art), sorted(l["cdn"] for l in art))
        check("lists a forum", any("threads" in l.get("path", "") for l in d.lines))
        keep = f"{d.home}/config/krew/prefs.json"
        check("remembers where it was", os.path.exists(keep) and json.load(open(keep))["place"] == "2000", os.path.exists(keep) and open(keep).read())
        # Blood's HTTP client puts its own name first unless told another (pkg/http).
        agents = {tuple(l["agents"]) for l in d.lines if "agents" in l}
        check("sends one User-Agent, never Blood's", agents and all(len(a) == 1 and "blood" not in a[0].lower() for a in agents), agents)

    if "acts" in out:
        c = out["acts"]
        sent = [l["body"] for l in c.rest("POST", "/channels/2001/messages")]
        check("answers a message", len(sent) > 1 and "message_reference" in sent[1], sent[1:2])
        check("edits from the menu", [l["body"] for l in c.lines if l.get("rest") == "PATCH"] == [{"content": "an answer of mine"}])
        check("deletes, once asked", len([l for l in c.lines if l.get("rest") == "DELETE"]) == 1)
        whole = [x for x in sent if isinstance(x, str)]
        if WINDOWS:
            skip("sends a file; tells of a private message elsewhere", "the dialog and the notification are the system's own here")
        else:
            check("sends a file", len(whole) == 1 and 'filename="a photo.png"' in whole[0] and '"attachments":[{"id":0,"filename":"a photo.png"}]' in whole[0] and "PNG" in whole[0], whole)
        check("writes in private", [l["body"]["content"] for l in c.rest("POST", "/channels/3001/messages")] == ["psst"])
        posts = [l["body"] for l in c.rest("POST", "/channels/2003/threads")]
        check("starts a forum's post", len(posts) == 1 and posts[0]["name"] == "A new *post*" and posts[0]["message"]["content"] == "with more to it" and posts[0]["applied_tags"] == ["301"], posts)

    if "forum" in out:
        f = out["forum"]
        seen = f.seen + [{"posts": [], "under": [], "word": "", "why": "", "at": ""}] * (12 - len(f.seen))
        start, first, end, typed, part, whole, other, hollow, refused, marked, keyed, back = seen[:12]
        # Not the question of Ctrl+K for a post called like that.
        asked = [l["query"] for l in f.rest("GET", "/channels/2003/threads/search") if not l["query"].startswith("name=quest&")]
        asked += [""] * (3 - len(asked))
        check("forum: asks again while Discord is sorting, and shows what came", len(asked) > 1 and asked[0] == asked[1] and len(first["posts"]) >= 25 and first["posts"][0] == "Read this first" and not first["why"], (asked[:2], first))
        check("forum: open and old posts both, without a word on it", "archived" not in asked[0] and "Old bug from last year" in end["posts"] and "How does it work?" in end["posts"], (asked[0], end["posts"]))
        check("forum: goes on at the end of the list", len(end["posts"]) == 31 and any("offset=25" in q for q in asked), (len(end["posts"]), asked[:4]))
        check("forum: five followed posts under it, and how many more", start["under"] == first["under"] and len(first["under"]) == 6 and first["under"][-1] == "2 more", (start["under"], first["under"]))
        check("forum: what one types is looked for, also after a click on the order, and titles are found at once", typed["posts"][:1] == ["Question about part 3"] or "Question about part 3" in typed["posts"], typed)
        check("forum: finds them again after being told to wait", sum("name=part%203" in q for q in asked) == 2 and "Question about part 30" in part["posts"] and part["word"] == f"{len(part['posts'])} posts", (part, asked))
        check("forum: Escape brings the whole forum back", len(whole["posts"]) == 31 and whole["word"] == "", (len(whole["posts"]), whole["word"]))
        check("forum: shows what Discord finds by another word", other["posts"] == ["Old bug from last year"] and other["word"] == "1 post", other)
        check("forum: an empty answer that promises more is the end", hollow["posts"] == [] and hollow["word"] == "0 posts" and sum("name=hollow" in q for q in asked) == 1, (hollow, asked))
        check("forum: a refusal is one calm sentence", refused["posts"] == [] and refused["why"] == "Discord does not let you look through the posts here", refused)
        check("forum: a mark and the order", "How does it work?" in marked["posts"] and "Question about part 3" not in marked["posts"] and "tag=302" in asked[-2] and "sort_by=creation_time" in asked[-2] and marked["word"].endswith(" posts"), (marked, asked[-3:]))
        check("forum: the keys go to a post and open it", keyed["at"] == keyed["posts"][1] if len(keyed["posts"]) > 1 else False, keyed)
        check("forum: the way back leads to the same place", back["posts"] == marked["posts"] and back["at"] == keyed["at"], back)
        kept = json.load(open(f"{f.home}/config/krew/prefs.json"))
        check("forum: remembers marks and order", kept["forum_tags"] == {"2003": ["302"]} and kept["forum_order"] == {"2003": 1}, (kept.get("forum_tags"), kept.get("forum_order")))

    if "strand" in out:
        f = out["strand"]
        blank = {"beside": "", "page": "", "open": "", "w": 0, "text": "", "other": ""}
        alone, one, both, answered, gone, pulled, closed, again, whole, back = (f.seen + [blank] * 10)[:10]
        said = [(l["path"].split("/")[4], l["body"]["content"], (l["body"].get("message_reference") or {}).get("message_id")) for l in f.rest("POST", "/messages")]
        check("strand: a click under a message opens the thread beside the channel", alone["beside"] == "" and one["beside"] == "Release notes" and one["page"] == "general" and one["open"] == "Release notes", (alone, one))
        check("strand: each box sends to its own list", [(c == "2001", t) for c, t, _ in said[:2]] == [(False, "said in the strand"), (True, "said in the hall")], said)
        check("strand: each box keeps what is written in it", both["open"] == "general" and both["text"] == "a draft for the hall" and both["other"] == "a draft for the strand", both)
        check("strand: an answer goes to the thread it was asked in", len(said) == 3 and said[2][0] == said[0][0] and said[2][1] == "a draft for the strand, answered" and said[2][2], said)
        deleted = [l["path"].split("/")[4] for l in f.lines if l.get("rest") == "DELETE" and "/messages/" in l["path"]]
        check("strand: deleting is done in the channel it was asked in", deleted == ["2001"] and gone["beside"] == "Release notes", deleted)
        acks = {l["path"].split("/")[4] for l in f.rest("POST", "/ack")}
        check("strand: both are marked as read, each by itself", {"2001", said[0][0] if said else ""} <= acks, acks)
        check("strand: the pin over the thread asks for what is pinned in it", [l["path"].split("/")[4] for l in f.rest("GET", "/pins")] == [said[0][0] if said else ""], [l["path"] for l in f.rest("GET", "/pins")])
        check("strand: the edge is pulled", pulled["w"] > one["w"] + 150, (one["w"], pulled["w"]))
        check("strand: Escape closes the thread, and the channel keeps its draft", closed["beside"] == "" and closed["open"] == "general" and closed["text"] == "a draft for the hall", closed)
        check("strand: forward again, open whole, and back", again["beside"] == "Release notes" and whole["beside"] == "" and whole["open"] == "Release notes" and back["open"] == "general" and back["beside"] == "", (again, whole, back))

    if "beside" in out:
        f = out["beside"]
        blank = {"posts": [], "beside": "", "open": "", "w": 0, "slide": -1, "text": ""}
        alone, one, two, pulled, closed, left, whole = (f.seen + [blank] * 7)[:7]
        said = f.rest("POST", "/messages")
        check("beside: a click opens the post beside its forum", alone["beside"] == "" and one["beside"] and one["beside"] == one["open"] and one["posts"] == alone["posts"], (alone, one))
        check("beside: what is written goes to the post", len(said) == 1 and said[0]["body"]["content"] == "written beside it" and said[0]["path"].split("/")[4] not in ("2001", "2003"), said)
        check("beside: another post, with a box of its own", two["beside"] and two["beside"] != one["beside"] and two["text"] == "", two)
        check("beside: the first one's draft is there again, and the edge is pulled", pulled["beside"] == one["beside"] and pulled["text"] == "a draft that stays" and pulled["w"] > one["w"] + 150, (one["w"], pulled))
        check("beside: Escape closes it and leaves the forum as it was", closed["beside"] == "" and closed["open"] == "questions" and closed["posts"] == alone["posts"] and closed["slide"] == alone["slide"], (alone["slide"], closed))
        check("beside: the way back then leaves the forum", left["open"] == "general", left["open"])
        check("beside: forward again, and open whole", whole["open"] == one["open"] and whole["beside"] == "", whole)
        check("beside: remembers how wide", json.load(open(f"{f.home}/config/krew/prefs.json"))["post_w"] > 0)
        check("beside: the forum is not asked anew for closing it", len([l for l in f.rest("GET", "/channels/2003/threads/search") if "tag=302" in l["query"]]) <= 2, [l["query"] for l in f.rest("GET", "/threads/search")])

    if "found" in out:
        f = out["found"]
        blank = {"open": False, "in": "", "text": "", "chips": [], "why": "", "busy": True, "hits": [], "leads": []}
        whole, here, bare, there, post, page, private, refused = (f.seen + [blank] * 8)[:8]
        asked = [(l["path"], l["query"]) for l in f.rest("GET", "/messages/search")]
        check("found: searches a server from a forum, again while Discord is sorting", whole["open"] and len(asked) > 1 and asked[0] == asked[1] and "author_id=" in asked[0][1] and "content=reply" in asked[0][1] and "channel_id" not in asked[0][1] and whole["hits"], (asked[:2], whole))
        check("found: a filter is a chip and leaves the text", whole["chips"] == ["From Ana 🌱"] and whole["text"] == "reply", whole)
        check("found: says which post something is from", all("›" in h[0] for h in whole["hits"] if h[0].startswith("questions")) and any(h[0].startswith("questions  ›  ") for h in whole["hits"]), whole["hits"][:3])
        check("found: one click to this channel alone", here["in"] == "questions" and any("channel_id=2003" in q for _, q in asked) and here["hits"], (here["in"], asked))
        check("found: a click on a filter lets go of it", bare["chips"] == [] and bare["hits"] and "author_id" not in asked[-3][1] and len(bare["hits"]) >= len(here["hits"]), (bare["chips"], asked))
        rooms = {l["path"].split("/")[4] for l in f.rest("GET", "/messages")}
        check("found: goes to the post a message is in", rooms - {"2001", "2002", "2003", "3001"} and not there["open"], (rooms, there["open"]))
        check("found: an old post is found by name through Discord", ["Old bug from last year", "questions  ·  Test Hall"] in post["leads"] and any("name=last%20year" in l["query"] for l in f.rest("GET", "/threads/search")), post["leads"])
        check("found: the settings by name", page["leads"][:1] == [["Take the noise out", "Settings  ·  Voice and video"]], page["leads"])
        check("found: a private chat", private["hits"] and private["hits"][0][1] == "hi there" and any(p.endswith("/channels/3001/messages/search") for p, _ in asked), (private, asked[-2:]))
        check("found: a refusal is one calm sentence", refused["why"] == "Discord does not let you search here" and not refused["hits"], refused)

    if "noticed" in out and WINDOWS:
        skip("noticed: a click on the desktop's own notice", "there the program has cards of its own; tools/tray.py tries them")
    elif "noticed" in out:
        c = out["noticed"]
        told = [x for x in c.called if x.startswith("notify-send|")]
        check("noticed: the notice offers a click", len(told) == 1 and "--action=default=Open" in told[0] and "open me" in told[0], c.called)
        check("noticed: the click opens the message", any("/channels/3001/messages" in l["path"] for l in c.lines if l.get("rest") == "GET"), [l["path"] for l in c.lines if l.get("rest") == "GET"][-6:])

    if "filmed" in out:
        c = out["filmed"]
        asks = [l["release"] for l in c.lines if "release" in l]
        check("filmed: asks once for the newest version, and tells nothing", len(asks) == 1 and asks[0].get("User-Agent") == "krew" and not {k.lower() for k in asks[0]} - {"user-agent", "accept", "host", "connection", "accept-encoding"}, asks)
        p = json.load(open(f"{c.home}/config/krew/prefs.json"))
        check("filmed: remembers the size, close messages and the version", p.get("size") == 110 and p.get("tight") is True and p.get("newer_own") == "v9.8.7" and p.get("newer_at", 0), p)
        check("filmed: streamer mode is off again after the program", p.get("stream") is False and p.get("stream_self") is False, p)
        if WINDOWS:
            skip("filmed: what notifications say", "they are the system's own here")
        else:
            told = [x for x in c.called if x.startswith("notify-send|")]
            check("filmed: hides what notifications say, and only as long", len(told) == 2 and "secret" not in told[0] and "A new message" in told[0] and "the second secret" in told[1], told)

    if "plays" in out:
        c = out["plays"]
        sent = [l["body"] for l in c.rest("POST", "/channels/2001/messages")]
        polls = [b["poll"] for b in sent if b.get("poll")]
        check("plays: asks a poll", len(polls) == 1 and polls[0]["question"]["text"] == "Tea or coffee?" and [a["poll_media"]["text"] for a in polls[0]["answers"]] == ["Tea", "Coffee"], sent)
        check("plays: finds and sends a GIF", any(b.get("content") == "https://tenor.com/view/a-cat-1" for b in sent) and any("q=cat" in l["query"] for l in c.rest("GET", "/gifs/search")), sent)
        check("plays: sends a sticker", any(b.get("sticker_ids") == ["801"] for b in sent), sent)
        on = [l["body"] for l in c.rest("POST", "/channels/3001/messages")]
        check("plays: forwards", len(on) == 1 and on[0]["message_reference"]["type"] == 1 and on[0]["message_reference"]["channel_id"] == "2001", on)
        quiet = [l["body"] for l in c.lines if l.get("rest") == "PATCH" and "/settings" in l["path"]]
        check("plays: mutes for an hour", any("mute_config" in json.dumps(b) and '"selected_time_window": 3600' in json.dumps(b) for b in quiet), quiet)
        found = [l["query"] for l in c.lines if l.get("path", "").endswith("/messages/search")]
        check("plays: searches by who and when", len(found) >= 1 and "author_id=1000002" in found[0] and "max_id=" in found[0] and "content=number" in found[0], found)

    if "pictures" in out:
        c = out["pictures"]
        check("pictures: a GIF of the search plays by itself", moved(1, 2, "320x200+423+298") > 0.03, moved(1, 2, "320x200+423+298"))
        check("pictures: so does a long one sent as a file", moved(1, 2, "320x200+423+511") > 0.03, moved(1, 2, "320x200+423+511"))
        # Once each for where it stands, and once more for the viewer; none is asked for over and over.
        asked = [l["cdn"] for l in c.lines if l.get("cdn", "").endswith(".mp4")]
        check("pictures: the film is fetched as often as it is shown anew", 2 <= len(asked) <= 3, asked)
        if WINDOWS:
            skip("pictures: goes to the clipboard as a PNG, both times", "Windows uses the system clipboard, not wl-copy or xclip; not checked here")
        else:
            check("pictures: goes to the clipboard as a PNG, both times", len([x for x in c.called if x == "wl-copy|--type|image/png|"]) == 2 and open(f"{c.home}/clipboard", "rb").read(8) == b"\x89PNG\r\n\x1a\n", c.called)
        saved = os.path.join(c.home, "home", "Downloads", "cat.mp4") if WINDOWS else os.path.join(c.home, "saved", "cat.mp4")
        check("pictures: is saved", os.path.exists(saved) and b"ftyp" in open(saved, "rb").read(12), os.listdir(c.home))
        check("pictures: escape goes from the menu to the picture, and then to the messages", moved(7, 8, "200x60+330+710") > 0.02, moved(7, 8, "200x60+330+710"))

    if "voice" in out:
        c = out["voice"]
        sent = [l["body"] for l in c.rest("POST", "/channels/2001/messages") if isinstance(l["body"], str)]
        body = sent[0] if len(sent) == 1 else ""
        wave = re.search(r'"waveform":"([^"]*)"', body)
        length = re.search(r'"duration_secs":([0-9.]+)', body)
        try:
            wave_bytes = len(base64.b64decode(wave.group(1))) if wave else 0
        except Exception:
            wave_bytes = 0
        check("voice: records one voice message", len(sent) == 1, [b[:300] for b in sent])
        check("voice: as an Ogg Opus file with its waveform and length",
              '"flags":8192' in body and ".ogg" in body and "OggS" in body and "OpusHead" in body and 8 <= wave_bytes <= 256 and length is not None and float(length.group(1)) >= 0.3,
              body[:1500])
        left = [x for x in os.listdir(os.path.join(c.home, "run")) if x.lower().startswith("voice-message")]
        check("voice: leaves no temporary file behind", not left, left)

    if "bots" in out:
        c = out["bots"]
        did = [l["body"] for l in c.rest("POST", "/interactions")]
        kinds = [b["type"] for b in did]
        check("bots: asks once for the commands", len(c.rest("GET", "/application-command-index")) == 1)
        check("bots: asks for suggestions, runs, presses, answers and chooses", kinds == [4, 2, 3, 5, 3, 3], did)
        run = next((b for b in did if b["type"] == 2), {"data": {}})
        check("bots: tells the command what was chosen", run["data"].get("id") == "901" and run["data"].get("options") == [{"type": 3, "name": "what", "value": "drill"}, {"type": 4, "name": "times", "value": 3}]
              and run.get("application_id") == "900" and run.get("session_id") == "s1" and run.get("guild_id") == "2000", run)
        form = next((b for b in did if b["type"] == 5), {"data": {}})
        check("bots: fills in its form", form["data"].get("custom_id") == "form" and form["data"].get("components", [{}])[0].get("components", [{}])[0].get("value") == "a good one", form)
        chose = [b["data"].get("values") for b in did if b["data"].get("custom_id") == "list"]
        check("bots: chooses from its list", chose == [["h", "d"]], chose)

    if "keeper" in out:
        c = out["keeper"]
        made = [l["body"] for l in c.rest("POST", "/guilds/2000/channels")]
        check("keeper: makes a channel and goes there", len(made) == 1 and made[0]["name"] == "workshop" and made[0]["type"] == 0 and c.rest("GET", "/channels/2050/messages"), made)
        role = [l["body"] for l in c.rest("PATCH", "/guilds/2000/roles/2100")]
        check("keeper: gives a role a right", len(role) == 1 and int(role[0]["permissions"]) == 16 and role[0]["name"] == "Hosts", role)
        check("keeper: bans, and says why", len(c.rest("PUT", "/bans/1000003")) == 1 and any(l.get("ruled") == "PUT" and l["why"] == "too loud" for l in c.lines), [l for l in c.lines if "ruled" in l])
        check("keeper: makes an invitation", len(c.rest("POST", "/channels/2050/invites")) + len(c.rest("POST", "/channels/2001/invites")) == 1)
        check("keeper: makes a server and goes there", [l["body"]["name"] for l in c.rest("POST", "/guilds")] == ["Shed"] and c.rest("GET", "/channels/4001/messages"), [l.get("path") for l in c.lines][-6:])

    if "phone" in out:
        p = out["phone"]
        check("phone: proves the key", any(l.get("qr_proof") for l in p.lines), p.lines[:6])
        try:
            code = subprocess.run(["zbarimg", "-q", "--raw", f"{shots}/phone-1.png"], capture_output=True, text=True).stdout.strip()
            check("phone: the code on the screen can be scanned", code.startswith("https://discord.com/ra/"), repr(code))
        except FileNotFoundError:
            print("skip  phone: zbarimg is not here to scan the code")
        check("phone: signs in with the token", any(l.get("gateway") == 2 and l["d"]["token"] == "test-token" for l in p.lines))
        kept = f"{p.home}/config/krew/token"
        check("phone: keeps the token where only the user can read it", os.path.exists(kept) and open(kept).read() == "test-token-2" and for_its_owner_alone(kept),
              [os.path.join(a, x) for a, _, c in os.walk(p.home) for x in c] + [open(kept).read() if os.path.exists(kept) else ""])

    if "page" in out and "left" in out and CHROME:
        p = out["page"]
        check("page: the sign-in profile had no account", p.profile["saw"] and not p.profile["account"], p.profile)
        ids = [l["d"]["token"] for l in p.lines if l.get("gateway") == 2]
        check("page: signs in with the token the page uses for Discord", ids == ["test-token"], ids)
        # What the page asks for itself comes first; Krew's own requests follow its sign-in.
        signed = next((i for i, l in enumerate(p.lines) if l.get("gateway") == 2), len(p.lines))
        took = [l["props"] for l in p.lines[signed:] if "rest" in l]
        first = next((l["d"] for l in p.lines if l.get("gateway") == 2), {})
        kept_private = os.path.exists(f"{p.home}/config/krew/guise.json") and (WINDOWS or os.stat(f"{p.home}/config/krew/guise.json").st_mode & 0o777 == 0o600)
        check("page: then looks like the browser it signed in with", took and all(t and t.get("client_build_number") == 123456 and t.get("system_locale") == "en-GB" and t.get("client_launch_id") != "11111111-1111-4111-8111-111111111111" for t in took)
              and first.get("properties", {}).get("client_build_number") == 123456 and kept_private, took[:1])
        check("page: leaves no browser and no profile behind", not browsers("page") and not os.path.exists(f"{p.home}/cache/krew/sign-in"), browsers("page"))
        pages = len([l for l in p.lines if "page" in l])
        scripts = len([l for l in p.lines if "script" in l])
        check("page: loads it again when a script was lost", pages == 2 and scripts >= 2, [l for l in p.lines if "page" in l or "script" in l])
        notes = open(f"{p.home}/cache/krew/sign-in.txt").read()
        check("page: writes down what Discord answered, and no secret", [l.split()[-1] for l in notes.split("\n") if "/auth/login" in l] == ["400", "400", "200"] and "(invalid-response)" in notes and "test-token" not in notes and "secret" not in notes, notes)
        if WINDOWS:
            skip("page: the browser tells the token, but not the password", "Windows starts the browser directly, so its pipe is not copied to a file")
        else:
            heard = open(f"{p.home}/heard", "rb").read()
            check("page: the browser tells the token, but not the password", b"test-token" in heard and b"/auth/login" in heard and b"a-secret-word" not in heard and base64.b64encode(b'{"password":"a-secret-word"}') not in heard)
        q = out["left"]
        check("left: opened the page twice, signed in never", len([l for l in q.lines if "page" in l]) == 2 and not [l for l in q.lines if "gateway" in l], q.lines)
        qnotes = open(f"{q.home}/cache/krew/sign-in.txt").read() if os.path.exists(f"{q.home}/cache/krew/sign-in.txt") else ""
        check("left: says the browser window was closed", "browser window was closed before anyone signed in" in qnotes.lower(), qnotes)
        check("left: leaves no browser and no profile behind", not browsers("left") and not os.path.exists(f"{q.home}/cache/krew/sign-in"), browsers("left"))

    if "late" in out and CHROME:
        p = out["late"]
        doors, words = [d for d in p.seen if "door" in d], []
        for d in doors:
            if d["door"] == "page" and d["wait"] not in words: words.append(d["wait"])
        lnotes = open(f"{p.home}/cache/krew/sign-in.txt").read()
        check("late: says at once that it opens the browser", bool(words) and words[0].startswith("Opening"), words)
        check("late: says that the browser is slow, with a way out", any("slow to open" in w and "phone" in w for w in words), words)
        check("late: waits for a browser that is slow to answer, and signs in", [l["d"]["token"] for l in p.lines if l.get("gateway") == 2] == ["test-token"], (words, lnotes, doors[-1:]))
        check("late: loads the page again although the browser took long to start", len([l for l in p.lines if "page" in l]) == 2, [l for l in p.lines if "page" in l or "script" in l])
        check("late: takes another folder while the first is held", p.second_folder and "could not be prepared" not in lnotes, lnotes)
        check("late: leaves no browser, and of the folders only the one that is held", not browsers("late") and not os.path.exists(f"{p.home}/cache/krew/sign-in-2"), browsers("late"))

    if "captcha" in out and CHROME:
        p = out["captcha"]
        cnotes = open(f"{p.home}/cache/krew/sign-in.txt", encoding="utf-8").read() if os.path.exists(f"{p.home}/cache/krew/sign-in.txt") else ""
        check("captcha: Discord's page opens by itself after the phone", len([l for l in p.lines if "page" in l]) == 2, [l for l in p.lines if "page" in l])
        check("captcha: a dropped code is followed by another, and that signs in", [l["d"]["token"] for l in p.lines if l.get("gateway") == 2] == ["test-token"], cnotes)
        check("captcha: writes down why, and no secret", "captcha" in cnotes and "no v\u00e1lido" in cnotes and "secret" not in cnotes and "test-token" not in cnotes, cnotes)
        check("captcha: leaves no browser and no profile behind", not browsers("captcha") and not os.path.exists(f"{p.home}/cache/krew/sign-in"), browsers("captcha"))

    if "person" in out and CHROME:
        p = out["person"]
        pnotes = open(f"{p.home}/cache/krew/sign-in.txt", encoding="utf-8").read() if os.path.exists(f"{p.home}/cache/krew/sign-in.txt") else ""
        asks = [l for l in p.lines if "person" in l]
        check("person: one scan is enough, and it is asked with what was solved", len(asks) == 3 and {l["ticket"] for l in asks} == {"ticket-1"} and asks[0]["heads"]["Key"] is None and asks[1]["heads"] == {"Key": "solved-site-1-data-1", "Rqtoken": "token-1", "Session-Id": "session-1"}, asks)
        check("person: and signs in", [l["d"]["token"] for l in p.lines if l.get("gateway") == 2] == ["test-token"], pnotes)
        check("person: writes down each step, and no secret", all(w in pnotes for w in ("scanned the code", "said yes", "captcha-required", "invalid-response", "was solved", "let the phone's sign-in through")) and not any(w in pnotes for w in ("ticket-1", "solved-site", "test-token")), pnotes)
        check("person: leaves no browser and no profile behind", not browsers("person") and not os.path.exists(f"{p.home}/cache/krew/sign-in"), browsers("person"))

    if "quits" in out and CHROME:
        p = out["quits"]
        ids = [l["d"]["token"] for l in p.lines if l.get("gateway") == 2]
        qnotes = open(f"{p.home}/cache/krew/sign-in.txt").read() if os.path.exists(f"{p.home}/cache/krew/sign-in.txt") else ""
        check("quits: signs in although the browser left at first", ids == ["test-token"], (ids, qnotes))
        check("quits: writes down which one left", qnotes.count("showed no page") == (2 if WINDOWS else 1) and "test-token" not in qnotes, qnotes)
        check("quits: leaves no browser and no profile behind", not browsers("quits") and not os.path.exists(f"{p.home}/cache/krew/sign-in"), browsers("quits"))

    if "bot" in out:
        b = out["bot"]
        first = [l["d"] for l in b.lines if l.get("gateway") == 2]
        check("bot: signs in, asking for less when refused", len(first) == 2 and first[1]["intents"] & 258 == 0 and first[1]["intents"] & 32768 and first[1]["token"] == "test-token", first)
        check("bot: reads and writes", len(b.rest("GET", "/channels/2001/messages")) >= 1 and [l["body"]["content"] for l in b.rest("POST", "/channels/2001/messages")] == ["hello from a bot"], b.lines[-8:])
        bots = [l for l in b.lines if "rest" in l]
        check("bot: says it is a bot", bots and all(l["agents"][0].startswith("DiscordBot (Krew") and l["props"] is None and l["cookie"] is None for l in bots) and all(l["call"][0].startswith("DiscordBot") for l in b.lines if "call" in l), bots[:1])
        check("bot: asks for nothing that bots may not", 14 not in [l.get("gateway") for l in b.lines] and not [l for l in b.lines if l.get("path", "").endswith(("/ack", "/settings", "/profile", "/search"))], [l.get("path") for l in b.lines])
        check("bot: has no inbox and no favourites to ask for", not [l for l in b.lines if "settings-proto" in l.get("path", "") or "/mentions" in l.get("path", "")], [l.get("path") for l in b.lines if "settings-proto" in l.get("path", "") or "mentions" in l.get("path", "")])

    if "names" in out:
        n = out["names"]
        asked = [l for l in n.lines if l.get("rest") == "GET" and "/reactions/" in l["path"]]
        check("asks who reacted once the mouse rests there, and for the full list", len(asked) == 2 and asked[0]["query"] == "limit=12&type=0" and asked[0]["path"].endswith("/reactions/%F0%9F%91%8D"), asked)
        check("keeps the last page for its owner alone", (WINDOWS or n.kept[1] == 0o600) and "look at this" in n.kept[0] and "test-token" not in n.kept[0], (n.kept[0][:300], oct(n.kept[1])))
        check("and shows it before Discord answers", dark_share(f"{shots}/names-3.png") < 0.97, dark_share(f"{shots}/names-3.png") if os.path.exists(f"{shots}/names-3.png") else "no picture")
        check("signing out takes it away", not os.path.exists(n.past), n.past)

    if "chain" in out:
        c = out["chain"]
        sent = [l["body"] for l in c.rest("POST", "/channels/2001/messages")]
        asked = [l["query"] for l in c.rest("GET", "/channels/2001/messages")]
        check("fetches what a chain began with", len([q for q in asked if "around=" in q]) == 1, asked)
        check("what is written beside the chat answers her", [b["content"] for b in sent] == ["it is", "quietly now"] and len({b["message_reference"]["message_id"] for b in sent}) == 1, sent)
        check("with a ping, unless the bell is off", [b.get("allowed_mentions", {}).get("replied_user", True) for b in sent] == [True, False], sent)

    if "files" in out:
        f = out["files"]
        # On Windows it is the folder for downloads of the test's own user.
        into = os.path.join(f.home, "home", "Downloads") if WINDOWS else os.path.join(f.home, "saved")
        saved = {n: os.path.getsize(os.path.join(into, n)) for n in (os.listdir(into) if os.path.isdir(into) else [])}
        check("saves a file whole, and never over another", saved == {"paper.txt": 2_700_000, "1-paper.txt": 2_700_000}, saved)
        kept = [n for n in ("0" * 32, "1" * 32, "notes.txt", "pasted/picture-1.png", "pasted/picture-2.png") if os.path.exists(f"{f.home}/cache/krew/{n}")]
        check("clears out old pictures and nothing else", kept == ["1" * 32, "notes.txt", "pasted/picture-2.png"], kept)

    if "gone" in out:
        g = out["gone"]
        late = [l for l in g.lines if "rest" in l and l["path"].startswith(("/api/v9/channels/2002", "/api/v9/channels/2003/threads"))]
        after = g.lines[g.lines.index(late[0]):] if late else []
        check("gone: asks nothing more once the sign-in is refused", late and len([l for l in after if "rest" in l]) <= 3 and len([l for l in g.lines if "call" in l]) == 1, [l.get("path") for l in after])
        check("gone: lets go of the token", not os.path.exists(f"{g.home}/config/krew/token"))

    if "shaky" in out:
        ops = [l["gateway"] for l in out["shaky"].lines if "gateway" in l]
        check("waits longer each time it loses the line", 2 <= ops.count(6) <= 4 and ops.count(2) == 1, ops)

    if "stickers" in out:
        t = out["stickers"]
        got = [l["cdn"] for l in t.lines if "cdn" in l and "/stickers/" in l["cdn"]]
        check("stickers: fetches each kind as what it is", bool(os.environ.get("FAKE_KINDS")) or {"/cdn/stickers/803.json", "/cdn/stickers/802.png", "/cdn/stickers/801.png"} <= set(got), got)
        if not os.environ.get("FAKE_KINDS"):
            from calls import pixels
            for n in (1, 2):
                w, h, at = pixels(f"{shots}/stickers-{n}.png")
                seen = {at(x, y)[:3] for x in range(320, 1000, 5) for y in range(100, 720, 5)}
                check(f"stickers: draws the vector one and the moving PNG in picture {n}", {(255, 0, 0), (0, 200, 0)} <= seen, sorted(seen)[:9])

    if "rail" in out:
        c = out["rail"]
        put = [base64.b64decode(l["body"]["settings"]) for l in c.rest("PATCH", "/users/@me/settings-proto/1")]
        at = lambda b, g: b.find(g.to_bytes(8, "little"))
        # The server that came last stood first.
        check("rail: a server that is pulled under the next is put there at Discord, once", len(put) == 1 and 0 <= at(put[0], 2000) < at(put[0], 6000), put)
        check("rail: a click on the face opens the conversation, which is read then", any("/channels/3001/messages/" in l["path"] and l["path"].endswith("/ack") for l in c.lines if l.get("rest") == "POST"), [l for l in c.lines if l.get("rest") == "POST"])

    if "newest" in out:
        c = out["newest"]
        asks = [l["release"] for l in c.lines if "release" in l]
        check("newest: asked at the start and with the button", len(asks) == 2 and all(x.get("User-Agent") == "krew" for x in asks), asks)

    if "shift" in out:
        c = out["shift"]
        sent = [l["body"] for l in c.rest("PATCH", "/guilds/6000/channels")]
        check("shift: a channel that is pulled under another category goes there, and takes over the rights only once that is said",
              sent[:2] == [[{"id": "6011", "position": 4, "parent_id": "6020"}], [{"id": "6011", "position": 4, "parent_id": "6020", "lock_permissions": True}]], sent)
        check("shift: a category moves as a whole", sent[2:] == [[{"id": "6020", "position": 0}, {"id": "6010", "position": 1}]], sent)

    if "wrong" in out:
        w = out["wrong"]
        check("a wrong token is tried once", [l["gateway"] for l in w.lines if "gateway" in l] == [2], w.lines[:5])
        check("removes a browser profile left by a crash at the next start", not os.path.exists(f"{w.home}/cache/krew/sign-in"), os.path.exists(f"{w.home}/cache/krew/sign-in"))

    if "board" in out:
        c = out["board"]
        asked = [l.get("path") for l in c.lines if l.get("rest") == "GET" and ("soundboard-sounds" in l.get("path", "") or "soundboard-default-sounds" in l.get("path", ""))]
        check("board: asks for the names of the soundboard", "/api/v9/guilds/2000/soundboard-sounds" in asked and "/api/v9/soundboard-default-sounds" in asked, asked)
        sent = [l["body"] for l in c.rest("POST", "/channels/2001/send-soundboard-sound")]
        check("board: the sound kept at hand stands first, and plays when the first tile is clicked", len(sent) == 1 and sent[0].get("sound_id") == "702" and sent[0].get("source_guild_id") == "2000", sent)
        check("board: the changed order is seen in the shelf", differ("board", 1, 2, "300x74+378+235") > 0.02, differ("board", 1, 2, "300x74+378+235"))
        check("board: the track in the settings page moves when it is clicked", differ("board", 4, 5, "400x60+700+220") > 0.005, differ("board", 4, 5, "400x60+700+220"))
        p = json.load(open(f"{c.home}/config/krew/prefs.json"))
        check("board: the favourite sound and the loudness of the soundboard are kept", p.get("sound_favs") == ["702"] and p.get("ears", {}).get("board") == 50, (p.get("sound_favs"), p.get("ears", {}).get("board")))

    if "calls" in out:
        c = out["calls"]
        op4 = [l["d"]["channel_id"] for l in c.lines if l.get("gateway") == 4]
        # And out of it when it is quit.
        check("calls: a click joins the voice channel, and only once", op4 in (["2004"], ["2004", None]), (op4, [(l.get("rest"), l.get("path"), l.get("query")) for l in c.lines if "rest" in l][-12:]))
        check("calls: the page of the voice channel opens", len(c.rest("GET", "/channels/2004/messages")) >= 1, [l.get("path") for l in c.lines if "2004" in l.get("path", "")])

    if "inbox" in out:
        c = out["inbox"]
        asked = [l for l in c.lines if l.get("rest") == "GET" and "/users/@me/mentions" in l.get("path", "")]
        check("inbox: asks for mentions with roles and everyone", len(asked) >= 1 and asked[0]["query"] == "limit=25&roles=true&everyone=true", asked[:2])
        previews = [l for l in c.lines if l.get("rest") == "GET" and l.get("query") == "limit=10"]
        check("inbox: fetches last messages only for a channel looked at", len(previews) == 1 and previews[0]["path"].endswith("/channels/2001/messages"), [(l.get("path"), l.get("query")) for l in previews])
        acks = [l for l in c.lines if l.get("rest") == "POST" and l.get("path", "").endswith("/read-states/ack-bulk")]
        states = [s for l in acks for s in (l.get("body") or {}).get("read_states", [])]
        check("inbox: marks read in one batch", len(acks) == 1 and any(s.get("channel_id") == "2002" and s.get("message_id") for s in states) and all(len((l.get("body") or {}).get("read_states", [])) <= 100 for l in acks), [l.get("body") for l in acks])
        ids = [l["mention"] for l in c.lines if "mention" in l]
        dels = [l for l in c.lines if l.get("rest") == "DELETE" and "/users/@me/mentions/" in l.get("path", "")]
        check("inbox: puts away the newest mention that came by the gateway", len(ids) == 3 and len(dels) == 1 and dels[0]["path"].endswith("/" + ids[-1]), (ids, [l.get("path") for l in dels]))

    if "unread" in out:
        c = out["unread"]
        after = [l["query"] for l in c.lines if l.get("rest") == "GET" and l.get("path", "").endswith("/channels/2001/messages") and "after=" in l.get("query", "")]
        around = [l["query"] for l in c.lines if l.get("rest") == "GET" and l.get("path", "").endswith("/channels/2001/messages") and "around=" in l.get("query", "")]
        acks = [l for l in c.lines if l.get("path", "").endswith("/ack") and l.get("rest") == "POST"]
        check("unread: opening far behind asks after the read mark", len([q for q in after if q.startswith("after=")]) == 1, after)
        check("unread: the first unread is loaded around, when one wants to go there", len(around) == 1, around)
        check("unread: opening it marks it read", len(acks) >= 1, [l.get("path") for l in c.lines if "ack" in l.get("path", "")])

    if "daily" in out:
        c = out["daily"]
        rail, tip = "60x56+6+70", "140x34+72+78"
        check("daily: who writes in private comes up above the servers", differ("daily", "0", "1", rail) > 0.05, differ("daily", "0", "1", rail))
        check("daily: the mouse on it says who that is", differ("daily", "1", "2", tip) > 0.1, differ("daily", "1", "2", tip))
        check("daily: a click opens the chat, and it leaves the rail", any("/channels/3001/messages" in l["path"] for l in c.lines if l.get("rest") == "GET") and differ("daily", "1", "3", rail) > 0.05 and differ("daily", "0", "3", "30x30+21+90") < 0.05, (differ("daily", "1", "3", rail), differ("daily", "0", "3", "30x30+21+90")))
        named = [l["body"] for l in c.rest("PATCH", "/relationships/1000002")]
        check("daily: a friend is called what one likes", named == [{"nickname": "Sprout"}], named)
        check("daily: and is found by that name", differ("daily", "4", "5", "500x40+400+140") < 0.02 and not c.rest("POST", "/users/@me/relationships"), differ("daily", "4", "5", "500x40+400+140"))
        blocks = [l["body"] for l in c.rest("PUT", "/relationships/1000002")]
        check("daily: blocking asks, and does it once that is answered", blocks == [{"type": 2}] and differ("daily", "4", "6", "400x160+420+300") > 0.02, blocks)
        bulk = [i["channel_id"] for l in c.rest("POST", "/read-states/ack-bulk") for i in l["body"]["read_states"]]
        check("daily: one key marks a server as read", bulk == ["2001"], bulk)

    if "peeps" in out:
        c = out["peeps"]
        asked = [l["path"].split("/streams/")[1] for l in c.lines if l.get("rest") == "GET" and "/streams/" in l["path"]]
        got = [l for l in c.lines if l.get("cdn") == "/cdn/peeps/ana.png"]
        spot = "300x160+370+140"
        check("peeps: asks for each screen once, while the mouse is on it", asked == ["guild:2000:2004:1000002/preview", "guild:2000:2004:1000003/preview"], asked)
        check("peeps: the picture is fetched and shown beside them", len(got) == 1 and differ("peeps", "1", "2", spot) > 0.1, (len(got), differ("peeps", "1", "2", spot)))
        check("peeps: where there is none its place says so", differ("peeps", "2", "3", spot) > 0.1 and differ("peeps", "1", "3", spot) > 0.02, differ("peeps", "2", "3", spot))
        check("peeps: gone with the mouse", differ("peeps", "1", "4", spot) < 0.02, differ("peeps", "1", "4", spot))
        check("peeps: no stream is opened for it", not any(l.get("gateway") == 20 for l in c.lines))
        kept = [f for d, _, fs in os.walk(os.path.join(c.home, "cache")) for f in fs]
        check("peeps: and it is not kept on the disk", not [f for f in kept if f == hashlib.sha256(f"http://127.0.0.1:{c.port}/cdn/peeps/ana.png".encode()).hexdigest()[:32]], kept)

    if "spells" in out:
        c = out["spells"]
        under = "300x5+410+749"
        check("spells: a line comes under wrong words once typing rests", differ("spells", "1", "2", under) > 0.05, differ("spells", "1", "2", under))
        check("spells: put right and learnt, the lines are gone", differ("spells", "2", "4", under) > 0.05, differ("spells", "2", "4", under))
        sent = c.rest("POST", "/channels/2001/messages")
        check("spells: the word is changed in what is sent", [l["body"]["content"] for l in sent] == ["hola wrong teh Ana jajaja", "so it is"], [l["body"] for l in sent])
        added = os.path.join(c.home, "words.added")
        check("spells: the other is the user's own word now", os.path.exists(added) and open(added).read() == "teh", os.path.exists(added))
        told = [l for l in c.lines if l.get("said")]
        check("spells: Shift+Up twice replies to the message above the last", len(sent) == 2 and sent[1]["body"].get("message_reference", {}).get("message_id") not in (None, told[0].get("id") if told else ""), sent[1:] and sent[1]["body"])

    if "drafts" in out:
        c = out["drafts"]
        sent = [l["body"]["content"] for l in c.rest("POST", "/channels/2001/messages")]
        check("drafts: what was written comes back after another channel", sent == ["a draft kept"], sent)
        path = os.path.join(c.home, "cache", "krew", "drafts.json")
        kept = json.load(open(path)) if os.path.exists(path) else {}
        drafts = kept.get("all", [])
        check("drafts: what was left is on disk at the end", any(str(d.get("channel")) == "2001" and d.get("text") == "left for later" for d in drafts), kept)
        check("drafts: only for the owner to read", WINDOWS or (os.stat(path).st_mode & 0o777 == 0o600), os.path.exists(path) and oct(os.stat(path).st_mode & 0o777))

    if "spanish" in out:
        c = out["spanish"]
        words, last = {}, ""
        if not os.path.exists(SPANISH):
            skip("spanish: nothing on the pages of the settings and in the menus is English", "the table of words is not here")
        else:
            for line in open(SPANISH, encoding="utf-8").read().split("\n"):
                if line.startswith("    "):
                    words[last] = line[4:]
                else:
                    last = line.lstrip("~")
        texts = [s for s in c.seen if "texts" in s]
        langs = [s["lang"] for s in texts]
        check("spanish: as the account in Discord, English at once by the setting, back, and with Discord to English", langs == ["es", "en"] + ["es"] * 9 + ["en"], langs)
        left = sorted({t for s in texts if s["lang"] == "es" for t in s["texts"] if words.get(t, t) != t})
        if words:
            check("spanish: nothing on the pages of the settings and in the menus is English", len(texts) > 9 and not left, left)
        check("spanish: in English nothing is Spanish", all("Apariencia" not in s["texts"] for s in texts if s["lang"] == "en"))
        leads = next((s["leads"] for s in c.seen if "leads" in s), [])
        check("spanish: the settings are found without the signs over letters", any("Micrófono" in l[0] for l in leads), leads)
        told = [l["d"]["properties"].get("system_locale") for l in c.lines if l.get("gateway") == 2]
        check("spanish: Discord is told of the same computer as before", told and all(t == "en-US" for t in told), told)
        door = [s for s in out["spanishdoor"].seen if "texts" in s]
        check("spanish: who is not signed in is spoken to as the system is", [s["lang"] for s in door] == ["es"], door)

    if "unkept" in out:
        check("unkept: settings, drafts and the last messages are written by themselves once the disk takes them", out["unkept"].there == [True, True, True], out["unkept"].there)

    if "unsent" in out:
        c = out["unsent"]
        before = json.loads(c.before_second.get("drafts.json", "{}"))
        held = before.get("unsent", [])
        note = held[0].get("note", {}) if len(held) == 1 else {}
        delivery = note.get("delivery", {})
        unsent_why = delivery.get("Failed", {}).get("0") if isinstance(delivery, dict) else None
        check("unsent: what was on its way at Quit is kept as failed", len(held) == 1 and note.get("text") == "held at the door"
              and unsent_why == "The program ended before it was sent" and str(note.get("channel")) == "2001" and note.get("nonce") == str(note.get("id")), before)
        posts = [l["body"] for l in c.rest("POST", "/channels/2001/messages") if isinstance(l.get("body"), dict) and l["body"].get("content") == "held at the door"]
        nonces = {b.get("nonce") for b in posts}
        check("unsent: sent again with the same nonce", len(posts) == 2 and len(nonces) == 1 and None not in nonces and note.get("nonce") in nonces, posts)
        said = [l for l in c.lines if l.get("said") and l.get("content") == "held at the door"]
        check("unsent: exactly one message arrived", len(said) == 1 and said[0].get("nonce") in nonces, said)
        after_path = os.path.join(c.home, "cache", "krew", "drafts.json")
        after = json.loads(open(after_path).read()) if os.path.exists(after_path) else {}
        check("unsent: once sent again it is not kept", after.get("unsent", []) == [], after)
        f = out["unsentfast"]
        fsent = [l for l in f.lines if l.get("said") and l.get("content") == "slow answer"]
        fpath = os.path.join(f.home, "cache", "krew", "drafts.json")
        fkept = json.loads(open(fpath).read()) if os.path.exists(fpath) else {}
        check("unsent: Quit waited for a short text and it arrived, so it is not kept", len(fsent) == 1 and fkept.get("unsent", []) == [], (fsent, fkept))

    if "tts" in out:
        c = out["tts"]
        sent = [l["body"] for l in c.rest("POST", "/channels/2001/messages") if isinstance(l.get("body"), dict)]
        mine = [b for b in sent if b.get("content") in ("hello there", "plain words")]
        check("tts: /tts words goes as words with tts true, plain words with tts false",
              len(mine) == 2 and any(b["content"] == "hello there" and b.get("tts") is True and b.get("nonce") for b in mine)
              and any(b["content"] == "plain words" and b.get("tts") is False for b in mine), sent)
        speech_path = os.path.join(c.home, "speech.txt")
        speech = open(speech_path, encoding="utf-8").read().splitlines() if os.path.exists(speech_path) else []
        check("tts: one's own is read once, then the other's, and the click on its speaker ends that; other channels are quiet",
              speech == ["Me said hello there", "Ana \U0001f331 said read this please", "(ended)"], speech)

    if "uploads" in out:
        c = out["uploads"]
        sent = [l for l in c.lines if l.get("rest") == "POST" and l.get("path", "").endswith("/channels/2001/messages")]
        body = sent[0]["body"] if len(sent) == 1 and isinstance(sent[0].get("body"), str) else ""
        at = (body.find('filename="SPOILER_two.bin"'), body.find('filename="cat.bin"'))
        good = (len(sent) == 1 and at[0] >= 0 and at[1] > at[0]
                and '"attachments":[{"id":0,"filename":"SPOILER_two.bin"},{"id":1,"filename":"cat.bin","description":"hello"}]' in body)
        check("uploads: spoiler, new name, description and order go with the files", good, body[:700])
        b = out["uploadbig"]
        check("uploads: a file over the limit is not sent and no request is made", len(b.rest("POST", "/channels/2001/messages")) == 0, [l.get("body") for l in b.rest("POST", "/channels/2001/messages")])

    if "favs" in out:
        c = out["favs"]
        gets = [l for l in c.lines if l.get("rest") == "GET" and "settings-proto/2" in l.get("path", "")]
        patches = [l for l in c.lines if l.get("rest") == "PATCH" and "settings-proto/2" in l.get("path", "")]
        versions = [(l.get("body") or {}).get("required_data_version") for l in patches]
        raw = [base64.b64decode((l.get("body") or {}).get("settings", "")) for l in patches]
        kept = all(b"\x62\x07keep-me" in r for r in raw) and any(b"skull" in r for r in raw) and b"skull" in (raw[-1] if raw else b"")
        check("favs: reads proto 2, gets told it changed, reads anew and tries once more", len(gets) >= 2 and len(patches) == 2 and versions == [7, 8], (len(gets), versions))
        check("favs: a change keeps every unknown field byte for byte", kept, [len(r) for r in raw])

    print(f"\n{'all well' if not failed else str(len(failed)) + ' wrong'}" + (f"; {len(skipped)} skipped" if skipped else "") + f"; pictures in {shots}")
    return 1 if failed else 0


code = 1
try:
    code = main()
finally:
    work.cleanup()
sys.exit(code)
