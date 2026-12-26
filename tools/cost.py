#!/usr/bin/env python3
"""What a built Krew costs while nobody touches it, on Windows: processor for each thread, wake-ups, graphics card, memory.

    python tools/cost.py KREW.EXE [CASE...] [--seconds N] [--json FILE] [--game FRAMES.EXE]

Cases: front (a still channel, in sight, with the keyboard), blur (in sight, another window has the keyboard), behind (another window
covers it), small (minimised), tray (beside the clock), call (in a call, everybody silent), talk (somebody speaks), watch (a stream among the
others), large (the stream has the window), both (a stream, and somebody speaks), watchbehind and
watchtray (a stream that nobody can see), left (after a call), demo and tide (the made-up accounts,
in which somebody speaks all the time).

--ears own gives the helper what people have by default, noise and echo taken out, with the first real microphone and speakers of this
computer: only where nobody is, as in a made-up Windows. Else the sound is made up and neither is done.
--where also samples what the busiest threads are doing, by module and offset.

With --game the made-up game of tools/frames_win.c, built by `clang -O2 frames_win.c -ld3d11 -ldxgi -ldxguid -luser32`, draws beside each
case and without Krew before and after it: how much longer its pictures take is said for each, and it fails where the slowest hundredth is
more than 2 % slower.

It has a Discord, folders, sound and a camera of its own: nothing of this computer's or its owner's is touched. Its windows stand on the last
screen, above the others, without taking the keyboard from anybody. It does not begin while something covers a whole screen.
"""
import ctypes, json, os, shutil, socket, struct, subprocess, sys, tempfile, threading, time, urllib.request
from ctypes import wintypes as w

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(here, "..", "helpers", "av", "test"))
user32, kernel32, ntdll = ctypes.WinDLL("user32"), ctypes.WinDLL("kernel32"), ctypes.WinDLL("ntdll")
pdh, psapi = ctypes.WinDLL("pdh"), ctypes.WinDLL("psapi")
# Where "Watch" stands on the third place in the call.
WATCH = [(893, 126), (893, 118), (893, 138)]
ME, ANA, HALL, ROOM = "1000001", "1000002", "2000", "2004"
user32.SetWindowPos.argtypes = [w.HWND, w.HWND, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, w.UINT]
user32.PostMessageW.argtypes = [w.HWND, w.UINT, w.WPARAM, w.LPARAM]
user32.GetWindowThreadProcessId.argtypes = [w.HWND, ctypes.POINTER(w.DWORD)]
user32.ShowWindow.argtypes = [w.HWND, ctypes.c_int]
user32.GetClientRect.argtypes = [w.HWND, ctypes.POINTER(w.RECT)]
user32.IsWindowVisible.argtypes = [w.HWND]
for f in (psapi.EnumProcessModulesEx, psapi.GetModuleInformation, psapi.GetModuleBaseNameW):
    f.restype = w.DWORD
kernel32.OpenThread.restype = kernel32.OpenProcess.restype = w.HANDLE
kernel32.CloseHandle.argtypes = [w.HANDLE]
kernel32.GetThreadDescription.argtypes = [w.HANDLE, ctypes.POINTER(ctypes.c_wchar_p)]
psapi.GetProcessMemoryInfo.argtypes = [w.HANDLE, ctypes.c_void_p, w.DWORD]


def covered():
    """Whether something has a whole screen: a game, a film, a talk."""
    state = ctypes.c_int()
    ctypes.windll.shell32.SHQueryUserNotificationState(ctypes.byref(state))
    return state.value in (2, 3, 4)


# ---- what a process used

def threads_of(pids):
    """{pid: {thread: (seconds of processor, times it was put on one)}}, as the system counts them."""
    size = 1 << 20
    while True:
        buf, need = ctypes.create_string_buffer(size), w.ULONG()
        if ntdll.NtQuerySystemInformation(5, buf, size, ctypes.byref(need)) == 0:
            break
        size = need.value + (1 << 18)
    out, at, raw = {}, 0, buf.raw
    while True:
        step, count = struct.unpack_from("<II", raw, at)
        pid = struct.unpack_from("<Q", raw, at + 80)[0]
        if pid in pids:
            mine = out[pid] = {}
            for i in range(count):
                p = at + 256 + i * 80
                kernel, user = struct.unpack_from("<qq", raw, p)
                tid = struct.unpack_from("<Q", raw, p + 48)[0]
                switches = struct.unpack_from("<I", raw, p + 64)[0]
                mine[tid] = ((kernel + user) / 1e7, switches)
        if not step:
            return out
        at += step


def modules_of(pid):
    """[(start, end, name)] of all that is loaded there."""
    h = kernel32.OpenProcess(0x0410, False, pid)
    if not h:
        return []
    all_, need = (ctypes.c_void_p * 1024)(), w.DWORD()
    psapi.EnumProcessModulesEx(w.HANDLE(h), all_, ctypes.sizeof(all_), ctypes.byref(need), 3)
    out = []
    for m in all_[:need.value // 8]:
        info, name = (ctypes.c_uint64 * 3)(), ctypes.create_unicode_buffer(260)
        psapi.GetModuleInformation(w.HANDLE(h), ctypes.c_void_p(m), info, 24)
        psapi.GetModuleBaseNameW(w.HANDLE(h), ctypes.c_void_p(m), name, 260)
        out.append((m, m + (info[1] & 0xFFFFFFFF), name.value))
    kernel32.CloseHandle(h)
    return out


def place(at, modules):
    for a, b, name in modules:
        if a <= at < b:
            return f"{name}+0x{at - a:x}"
    return "?"


def thread_name(tid, modules=()):
    """What it is called, or where it begins."""
    h = kernel32.OpenThread(0x0840, False, tid)
    if not h:
        return "gone"
    name, start = ctypes.c_wchar_p(), ctypes.c_uint64()
    kernel32.GetThreadDescription(h, ctypes.byref(name))
    ntdll.NtQueryInformationThread(w.HANDLE(h), 9, ctypes.byref(start), 8, None)
    kernel32.CloseHandle(h)
    return name.value or place(start.value, modules)


def where(pid, tids, seconds=4):
    """{thread: [(share of its running, module+offset)]}: looks at each every few milliseconds, and counts what it sees when it has run since."""
    from collections import Counter
    modules, seen, open_ = modules_of(pid), {t: Counter() for t in tids}, {}
    room = ctypes.create_string_buffer(1232 + 16)
    ctx = (ctypes.addressof(room) + 15) & ~15
    for t in tids:
        if h := kernel32.OpenThread(0x004A, False, t):
            open_[t] = (w.HANDLE(h), ctypes.c_uint64())
    end = time.perf_counter() + seconds
    while time.perf_counter() < end:
        for t, (h, last) in open_.items():
            now = ctypes.c_uint64()
            kernel32.QueryThreadCycleTime(h, ctypes.byref(now))
            # Looking at it takes a little of its time too.
            if now.value - last.value < 40000:
                last.value = now.value
                continue
            last.value = now.value
            if kernel32.SuspendThread(h) == 0xFFFFFFFF:
                continue
            ctypes.memset(ctx, 0, 1232)
            ctypes.c_uint32.from_address(ctx + 48).value = 0x100001
            if kernel32.GetThreadContext(h, ctypes.c_void_p(ctx)):
                seen[t][place(ctypes.c_uint64.from_address(ctx + 248).value, modules)] += 1
            kernel32.ResumeThread(h)
        time.sleep(0.001)
    for h, _ in open_.values():
        kernel32.CloseHandle(h)
    out = {}
    for t, c in seen.items():
        by = Counter()
        for p, n in c.items():
            by[p.split("+")[0]] += n
        out[t] = {"modules": by.most_common(4), "places": c.most_common(60), "seen": sum(c.values())}
    return out


def memory(pid):
    h = kernel32.OpenProcess(0x1000, False, pid)
    buf = (ctypes.c_size_t * 11)()
    ctypes.cast(buf, ctypes.POINTER(w.DWORD))[0] = ctypes.sizeof(buf)
    psapi.GetProcessMemoryInfo(h, buf, ctypes.sizeof(buf))
    kernel32.CloseHandle(h)
    # After cb and faults: peak set, set, four of pools, page file, its peak, private.
    return {"set": buf[2] / 2**20, "private": buf[9] / 2**20}


class Card:
    """The share of the graphics card's engines that processes use, from the system's own counters."""

    def __init__(self, pids):
        self.q, self.counters = ctypes.c_void_p(), []
        pdh.PdhOpenQueryW(None, 0, ctypes.byref(self.q))
        for pid in pids:
            c = ctypes.c_void_p()
            if pdh.PdhAddEnglishCounterW(self.q, f"\\GPU Engine(pid_{pid}_*)\\Utilization Percentage", 0, ctypes.byref(c)) == 0:
                self.counters.append(c)
        pdh.PdhCollectQueryData(self.q)

    def used(self):
        pdh.PdhCollectQueryData(self.q)
        total = 0.0
        for c in self.counters:
            size, count = w.DWORD(0), w.DWORD(0)
            pdh.PdhGetFormattedCounterArrayW(c, 0x200, ctypes.byref(size), ctypes.byref(count), None)
            if not size.value:
                continue
            buf = ctypes.create_string_buffer(size.value)
            if pdh.PdhGetFormattedCounterArrayW(c, 0x200, ctypes.byref(size), ctypes.byref(count), buf) == 0:
                total += sum(struct.unpack_from("<d", buf.raw, i * 24 + 16)[0] for i in range(count.value))
        pdh.PdhCloseQuery(self.q)
        return total


def measure(pids, seconds):
    card, before, t0 = Card(pids), threads_of(pids), time.perf_counter()
    time.sleep(seconds)
    after, t1 = threads_of(pids), time.perf_counter()
    out = {"seconds": t1 - t0, "card": card.used(), "of": {}}
    for pid, now in after.items():
        rows, modules = [], modules_of(pid)
        for tid, (used, woken) in now.items():
            u0, w0 = before.get(pid, {}).get(tid, (0, 0))
            rows.append((100 * (used - u0) / (t1 - t0), (woken - w0) / (t1 - t0), thread_name(tid, modules), tid))
        rows.sort(reverse=True)
        out["of"][pid] = {"processor": sum(r[0] for r in rows), "wakes": sum(r[1] for r in rows), "threads": rows[:12], **memory(pid)}
        if WHERE:
            out["of"][pid]["where"] = where(pid, [r[3] for r in rows[:4] if r[0] > 0.05])
    return out


# ---- one Krew with a world of its own

WHERE, OWN = "--where" in sys.argv, "--ears own" in " ".join(sys.argv)


def real_ears(helper, folder):
    """The first microphone and speakers there are."""
    from helper import Helper
    h = Helper(helper, folder, name="ask")
    h.do("devices")
    d = h.wait(on="devices")
    h.close()
    first = lambda all_: next((x["id"] if isinstance(x, dict) else x for x in all_), "")
    return first(d["inputs"]), first(d["outputs"])


def until(what, seconds=10):
    end = time.monotonic() + seconds
    while not what():
        if time.monotonic() > end:
            return False
        time.sleep(0.05)
    return True


def last_screen():
    """The corner of the screen that is furthest from the first one."""
    found = []
    kind = ctypes.WINFUNCTYPE(w.BOOL, w.HMONITOR, w.HDC, ctypes.POINTER(w.RECT), w.LPARAM)
    user32.EnumDisplayMonitors(None, None, kind(lambda m, d, r, l: found.append((r[0].left, r[0].top)) or True), 0)
    return max(found, key=lambda p: abs(p[0]) + abs(p[1]))


class Krew:
    def __init__(self, exe, demo=None, talk=False, stream=False, env=None):
        self.home, self.extra, self.voice = tempfile.mkdtemp(prefix="krew-cost-"), [], None
        for n in ("config/krew", "cache", "user", "run"):
            os.makedirs(os.path.join(self.home, n))
        e = {k: v for k, v in os.environ.items() if not k.upper().startswith("KREW_")}
        at = lambda n: os.path.join(self.home, n)
        e.update(APPDATA=at("config"), LOCALAPPDATA=at("cache"), USERPROFILE=at("user"), HOME=at("user"), TEMP=at("run"), TMP=at("run"), KREW_TIMES="1", **(env or {}))
        words = [exe]
        self.discord = None
        if demo is not None:
            words.append("--demo")
            e["KREW_DEMO"] = demo
        else:
            helper = os.path.join(os.path.dirname(exe), "krew-av.exe")
            with socket.socket() as s:
                s.bind(("127.0.0.1", 0))
                self.port = s.getsockname()[1]
            self.log = at("discord.log")
            self.discord = subprocess.Popen([sys.executable, os.path.join(here, "fake_discord.py"), str(self.port), self.log, "calls"], creationflags=0x08000000)
            until(lambda: self.reach())
            ears = {"input": "quiet:", "output": "raw:" + at("heard.f32"), "gate": 1, "clean": False, "echo": False}
            if OWN:
                inp, out = real_ears(helper, at("run"))
                print(f"{'':14}   microphone {inp!r}, speakers {out!r}")
                ears = {"input": inp, "output": out}
            json.dump({"notify": False, "ears": ears}, open(at("config/krew/prefs.json"), "w"))
            e.update(KREW_TEST_SERVER=f"127.0.0.1:{self.port}", KREW_TOKEN="test-token", KREW_AV=helper, KREW_AV_TEST="1", KREW_TEST_TRAY=f"cost{os.getpid()}")
            from server import Server
            self.voice = Server()
        self.said = open(at("said.txt"), "w")
        # Shown without the keyboard, if the program leaves that to whoever starts it.
        info = subprocess.STARTUPINFO()
        info.dwFlags, info.wShowWindow = 1, 4
        self.p = subprocess.Popen(words, env=e, stdout=self.said, stderr=self.said, startupinfo=info)
        self.lines, self.over, self.inside = [], threading.Event(), False
        if self.discord:
            threading.Thread(target=self.follow, daemon=True).start()
        self.hwnd = 0
        until(self.find, 15)
        x, y = last_screen()
        user32.SetWindowPos(self.hwnd, -1, x + 60, y + 60, 1280, 800, 0x0010)

    def find(self):
        got = []
        kind = ctypes.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)

        def look(h, l):
            pid, r = w.DWORD(), w.RECT()
            user32.GetWindowThreadProcessId(h, ctypes.byref(pid))
            user32.GetClientRect(h, ctypes.byref(r))
            if pid.value == self.p.pid and user32.IsWindowVisible(h) and r.right > 600:
                got.append(h)
            return True
        user32.EnumWindows(kind(look), 0)
        self.hwnd = got[0] if got else 0
        return bool(got)

    def reach(self):
        try:
            socket.create_connection(("127.0.0.1", self.port), 0.1).close()
            return True
        except OSError:
            return False

    def follow(self):
        rest = ""
        with open(self.log) as f:
            while not self.over.is_set():
                rest += f.read()
                *whole, rest = rest.split("\n")
                for l in map(json.loads, whole):
                    self.lines.append(l)
                    if "gateway" in l:
                        self.told(l["gateway"], l["d"])
                time.sleep(0.05)

    def event(self, kind, **d):
        req = urllib.request.Request(f"http://127.0.0.1:{self.port}/control", json.dumps({"event": kind, "d": d}).encode())
        urllib.request.urlopen(req, timeout=3).read()

    def place(self, user, **k):
        self.event("VOICE_STATE_UPDATE", guild_id=HALL, channel_id=ROOM, user_id=user, session_id="s" + user, self_mute=False, self_deaf=False, mute=False, deaf=False, suppress=False, **k)

    def told(self, op, d):
        if op == 4:
            first, self.inside = not self.inside, d["channel_id"] is not None
            self.event("VOICE_STATE_UPDATE", guild_id=d["guild_id"], channel_id=d["channel_id"], user_id=ME, session_id="s" + ME, self_mute=d["self_mute"], self_deaf=d["self_deaf"],
                       self_video=d["self_video"], mute=False, deaf=False, suppress=False)
            if self.inside and first:
                self.event("VOICE_SERVER_UPDATE", guild_id=d["guild_id"], token="tok-" + ME, endpoint=self.voice.endpoint)
        if op == 20:
            self.event("STREAM_CREATE", stream_key=d["stream_key"], rtc_server_id="900", rtc_channel_id=ROOM, region="here", viewer_ids=[ME], paused=False)
            self.event("STREAM_SERVER_UPDATE", stream_key=d["stream_key"], guild_id=None, token="tok-" + ME, endpoint=self.voice.endpoint)

    def ready(self):
        until(lambda: any(l.get("gateway") == 2 for l in self.lines), 15)
        time.sleep(2)

    # The mouse and the keyboard are the owner's: only this window is told of some, by messages.
    def scale(self): return user32.GetDpiForWindow(self.hwnd) / 96

    def bar(self):
        """How high the bar is that Krew draws itself; the page, whose places are given here, begins below it. None in versions before 0.9.0."""
        r, p = w.RECT(), w.POINT(0, 0)
        user32.GetWindowRect(w.HWND(self.hwnd), ctypes.byref(r))
        user32.ClientToScreen(w.HWND(self.hwnd), ctypes.byref(p))
        return 32 if p.y == r.top else 0

    def mouse(self, x, y, button=None):
        k, y = self.scale(), y + self.bar()
        at = int(y * k) << 16 | int(x * k) & 0xFFFF
        user32.PostMessageW(self.hwnd, 0x0200, 0, at)
        if button:
            time.sleep(0.12)
            down, up = (0x0201, 0x0202) if button == "left" else (0x0204, 0x0205)
            user32.PostMessageW(self.hwnd, down, 1 if button == "left" else 2, at)
            time.sleep(0.06)
            user32.PostMessageW(self.hwnd, up, 0, at)

    def keyboard(self, on): user32.PostMessageW(self.hwnd, 0x0007 if on else 0x0008, 0, 0)

    def close(self):
        self.over.set()
        user32.PostMessageW(self.hwnd, 0x0010, 0, 0)
        try:
            self.p.wait(1.5)
        except subprocess.TimeoutExpired:
            self.p.kill()  # beside the clock closing only hides it; this one is ours
            self.p.wait()
        for x in self.extra:
            x.close()
        if self.discord:
            self.discord.kill()
            self.discord.wait()
        self.said.close()
        text = open(self.said.name, encoding="utf-8", errors="replace", newline="").read()
        time.sleep(0.4)
        shutil.rmtree(self.home, ignore_errors=True)
        return text


def children(pid):
    """Processes that `pid` started, from the system's list."""
    class Entry(ctypes.Structure):
        _fields_ = [("size", w.DWORD), ("use", w.DWORD), ("pid", w.DWORD), ("heap", ctypes.c_size_t), ("module", w.DWORD), ("threads", w.DWORD), ("parent", w.DWORD), ("base", w.LONG), ("flags", w.DWORD), ("file", ctypes.c_char * 260)]
    kernel32.CreateToolhelp32Snapshot.restype = w.HANDLE
    snap = kernel32.CreateToolhelp32Snapshot(2, 0)
    e, out = Entry(), []
    e.size = ctypes.sizeof(e)
    more = kernel32.Process32First(w.HANDLE(snap), ctypes.byref(e))
    while more:
        if e.parent == pid:
            out.append(e.pid)
        more = kernel32.Process32Next(w.HANDLE(snap), ctypes.byref(e))
    kernel32.CloseHandle(w.HANDLE(snap))
    return out


def front(hwnd):
    """Gives a window the front and the keyboard. Windows lets only whoever was used last do that, so a key is pressed for it: only where nobody is."""
    if OWN:
        user32.keybd_event(0x12, 0, 0, 0)
        user32.keybd_event(0x12, 0, 2, 0)
        user32.SetForegroundWindow(w.HWND(hwnd))
        time.sleep(0.3)
        print(f"{'':14}   in front: {user32.GetForegroundWindow() == hwnd}")


def prepared(k, case):
    """Brings Krew to what the case is about."""
    if case in ("demo", "tide"):
        k.keyboard(True)
        return
    k.ready()
    k.mouse(40, 105, "left")  # the server; its first channel opens
    time.sleep(1.2)
    k.mouse(700, 420)
    streams, speaks = case.startswith(("watch", "large", "both")), case in ("talk", "both")
    if streams or speaks or case in ("call", "left"):
        from helper import Helper
        from window import TestWindow
        folder = os.path.join(k.home, "ana")
        os.makedirs(folder)
        env = {}
        if streams:
            film = TestWindow(width=1920, height=1080, busy=True, offscreen=True)
            k.extra.append(film)
            env["KREW_AV_TEST_WINDOW"] = str(film.hwnd)
        k.voice.groups.update({"900": 899})
        k.place(ANA, self_stream=streams)
        a = Helper(os.path.join(os.path.dirname(k.exe), "krew-av.exe"), folder, name="ana", mic="tone:1000" if speaks else "quiet:", env=env)
        k.extra.insert(0, a)

        def go(room, group, kind, name, own):
            a.do("call", id=name, kind=kind, endpoint=k.voice.endpoint, server=room, channel=ROOM, user=ANA, session="s" + ANA, token="tok-" + ANA, group=group, own=own)
            a.wait(on="call", id=name, state="up")
        go(HALL, ROOM, "voice", "c", False)
        k.mouse(160, 190, "right")
        time.sleep(0.5)
        k.mouse(200, 212, "left")  # "Join the call" is the first in the menu
        until(lambda: k.inside, 6)
        time.sleep(1.5)
        if streams:
            go("900", "899", "stream", "mine", True)
            a.do("screen", id="mine", on=True, source=f"w:{film.hwnd}", w=1920, h=1080, fps=60, sound=False)
            time.sleep(1)
            k.pictures = lambda: len(k.voice.rooms["900"].conns)
        if streams:
            # "Watch" stands in the middle of the place where the stream will be.
            r = w.RECT()
            user32.GetClientRect(k.hwnd, ctypes.byref(r))
            for x, y in WATCH:
                k.mouse(x, y, "left")
                if until(lambda: any(l.get("gateway") == 20 for l in k.lines), 2):
                    break
            print(f"{'':14}   watching: {any(l.get('gateway') == 20 for l in k.lines)}")
        if case == "left":
            time.sleep(3)
            r = w.RECT()
            user32.GetClientRect(k.hwnd, ctypes.byref(r))
            k.mouse(316, r.bottom / k.scale() - k.bar() - 133, "left")
            print(f"{'':14}   left the call: {until(lambda: not k.inside, 3)}")
        k.mouse(700, 620)
    if not case.endswith(("behind", "tray", "small")):
        front(k.hwnd if case not in ("blur", "watch") else user32.GetShellWindow())
    k.keyboard(case != "blur" and not case.startswith("watch"))
    if case.endswith("behind"):
        from window import TestWindow
        x, y = last_screen()
        over = TestWindow(width=1400, height=900, x=x + 20, y=y + 20)
        k.extra.append(over)
        user32.SetWindowPos(k.hwnd, -2, 0, 0, 0, 0, 0x0013)
        user32.SetWindowPos(over.hwnd, -1, 0, 0, 0, 0, 0x0013)
        k.keyboard(False)
        front(over.hwnd)
    if case == "small":
        user32.ShowWindow(k.hwnd, 7)  # minimised, and nobody else gets the keyboard
        k.keyboard(False)
    if case.endswith("tray"):
        user32.PostMessageW(k.hwnd, 0x0010, 0, 0)
        k.keyboard(False)


def main():
    words, seconds, out = sys.argv[1:], 8.0, None
    if "--seconds" in words:
        i = words.index("--seconds")
        seconds = float(words[i + 1])
        del words[i:i + 2]
    if "--json" in words:
        i = words.index("--json")
        out = words[i + 1]
        del words[i:i + 2]
    game = None
    if "--game" in words:
        i = words.index("--game")
        game = os.path.abspath(words[i + 1])
        del words[i:i + 2]
    words = [x for x in words if x not in ("--where", "--ears", "own")]
    exe, cases = os.path.abspath(words[0]), words[1:] or ["front", "blur", "behind", "small", "tray", "call", "talk", "demo", "tide"]
    got, slower = {}, []

    def play():
        x, y = last_screen()
        r = subprocess.run([game, "10", str(x + 1360), str(y + 60), "480", "270"], capture_output=True, text=True, timeout=60)
        if r.returncode:
            sys.exit(f"cost: the made-up game ended with {r.returncode}")
        return json.loads(r.stdout)

    for case in cases:
        alone = play() if game else None
        if covered():
            sys.exit("cost: something covers a whole screen, not now")
        k = Krew(exe, demo={"demo": "", "tide": "tide"}.get(case))
        k.exe = exe
        try:
            prepared(k, case)
            if os.environ.get("KREW_COST_SHOT"):
                shot(k.hwnd, os.path.join(os.environ["KREW_COST_SHOT"], case + ".png"))
            time.sleep(14)  # what the last things did has settled, the blood in the sign as well
            pids = [k.p.pid, *children(k.p.pid)]
            began = os.path.getsize(k.said.name)
            m = got[case] = measure(set(pids), seconds)
            time.sleep(0.2)
            ended = os.path.getsize(k.said.name)
            beside = play() if game else None
        finally:
            text = k.close()
        if game:
            # The computer itself is not always as fast, so it is seen before and after.
            after = play()
            m["game"] = {"alone": alone, "beside": beside, "after": after}
            base = (alone["worst1"] + after["worst1"]) / 2
            more = 100 * (beside["worst1"] / base - 1)
            unsure = 100 * abs(alone["worst1"] - after["worst1"]) / base
            print(f"{case:7}game    average {beside['average']:.3f} ms (alone {(alone['average'] + after['average']) / 2:.3f}), slowest hundredth {beside['worst1']:.3f} ms (alone {base:.3f}): {more:+.1f} %, the same twice without Krew {unsure:.1f} %")
            if more > max(2, unsure):
                slower.append(case)
        for i, pid in enumerate(pids):
            if pid not in m["of"]:
                continue
            o = m["of"][pid]
            print(f"{case if not i else '':7}{'krew' if not i else 'helper':7} processor {o['processor']:6.2f} %  wakes {o['wakes']:6.0f}/s  private {o['private']:5.0f} MB  set {o['set']:5.0f} MB"
                  + (f"  card {m['card']:.1f} %" if not i else ""), flush=True)
            for u, n, name, tid in o["threads"][:7]:
                if u > 0.02 or n > 5:
                    seen = o.get("where", {}).get(tid)
                    print(f"{'':14}   {name[:34]:34} {u:6.2f} %  {n:6.0f}/s" + (("   " + ", ".join(f"{m} {100 * c // max(seen['seen'], 1)} %" for m, c in seen["modules"])) if seen else ""))
        for l in text.encode("utf-8", "replace")[began:ended].decode("utf-8", "replace").splitlines()[:14]:
            print(f"{'':14}   {l.strip()}")
    if out:
        json.dump(got, open(out, "w"), indent=1)
    if slower:
        sys.exit("WRONG: the game was slower beside " + ", ".join(slower))


def shot(hwnd, path):
    """What the window shows, as its own picture: to see that the case is what it says."""
    r = w.RECT()
    user32.GetClientRect(hwnd, ctypes.byref(r))
    gdi = ctypes.WinDLL("gdi32")
    for f in (user32.GetDC, gdi.CreateCompatibleDC, gdi.CreateCompatibleBitmap):
        f.restype = ctypes.c_void_p
    screen = ctypes.c_void_p(user32.GetDC(None))
    dc = ctypes.c_void_p(gdi.CreateCompatibleDC(screen))
    bmp = ctypes.c_void_p(gdi.CreateCompatibleBitmap(screen, r.right, r.bottom))
    gdi.SelectObject(dc, bmp)
    user32.PrintWindow(hwnd, dc, 3)
    head = struct.pack("<IiiHHIIiiII", 40, r.right, -r.bottom, 1, 32, 0, 0, 0, 0, 0, 0)
    bits = ctypes.create_string_buffer(r.right * r.bottom * 4)
    gdi.GetDIBits(dc, bmp, 0, r.bottom, bits, ctypes.create_string_buffer(head), 0)
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "bgr0", "-s", f"{r.right}x{r.bottom}", "-i", "-", path], input=bits.raw)


if __name__ == "__main__":
    # Threads of the made-up servers and windows would keep it alive.
    code = 1
    try:
        main()
        code = 0
    except SystemExit as e:
        print(e)
    except BaseException:
        import traceback
        traceback.print_exc(file=sys.stdout)
    sys.stdout.flush()
    os._exit(code)
