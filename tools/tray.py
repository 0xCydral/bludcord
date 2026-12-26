#!/usr/bin/env python3
"""Runs a built krew.exe on Windows against tools/fake_discord.py and checks its window icon and
the icon beside the clock.

    tools/tray.py path/to/krew.exe [FOLDER FOR PICTURES [cards|badge|sight]]

With `badge` only a taskbar that comes late is tried, with `cards` only the cards for what came. They stand off the screen, where nobody sees them.
With `sight` only what hides the window and what does not.

Its settings, cache and saved files go to a temporary folder of their own, and the tray and the one
copy of the program use a name of their own, so a Krew that is already running is left alone.
The windows are shown without taking the focus where Windows lets them.
"""
import ctypes, json, os, shutil, socket, subprocess, sys, tempfile, time, urllib.request, uuid, winreg
from ctypes import wintypes

here = os.path.dirname(os.path.abspath(__file__))
WINDOWS = os.name == "nt"
if not WINDOWS:
    sys.exit("tools/tray.py is for Windows alone")
app = os.path.abspath(sys.argv[1])
shots = os.path.abspath(sys.argv[2]) if len(sys.argv) > 2 else tempfile.mkdtemp(prefix="krew-tray-shots-")
os.makedirs(shots, exist_ok=True)
work = tempfile.TemporaryDirectory(prefix="krew-tray-")
helper = os.path.join(os.path.dirname(app), "krew-av.exe")
failed, skipped = [], []

user32 = ctypes.WinDLL("user32", use_last_error=True)
shell32 = ctypes.WinDLL("shell32", use_last_error=True)
gdi32 = ctypes.WinDLL("gdi32", use_last_error=True)
kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)

LRESULT = ctypes.c_ssize_t
user32.SendMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
user32.SendMessageW.restype = LRESULT
user32.PostMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
user32.PostMessageW.restype = wintypes.BOOL
user32.GetWindowThreadProcessId.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.DWORD)]
user32.GetWindowThreadProcessId.restype = wintypes.DWORD
user32.GetClassNameW.argtypes = [wintypes.HWND, wintypes.LPWSTR, ctypes.c_int]
user32.GetWindowTextW.argtypes = [wintypes.HWND, wintypes.LPWSTR, ctypes.c_int]
user32.IsWindowVisible.argtypes = [wintypes.HWND]
user32.IsWindow.argtypes = [wintypes.HWND]
user32.IsZoomed.argtypes = [wintypes.HWND]
user32.IsIconic.argtypes = [wintypes.HWND]
user32.GetWindowRect.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.RECT)]
user32.GetClientRect.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.RECT)]
user32.ShowWindow.argtypes = [wintypes.HWND, ctypes.c_int]
user32.GetDpiForWindow.argtypes = [wintypes.HWND]
user32.SetWindowPos.argtypes = [wintypes.HWND, wintypes.HWND] + [ctypes.c_int] * 4 + [wintypes.UINT]
user32.GetDpiForWindow.restype = wintypes.UINT
user32.GetSystemMetricsForDpi.argtypes = [ctypes.c_int, wintypes.UINT]
user32.GetSystemMetricsForDpi.restype = ctypes.c_int
user32.GetClassLongPtrW.argtypes = [wintypes.HWND, ctypes.c_int]
user32.GetClassLongPtrW.restype = ctypes.c_ssize_t
user32.LoadImageW.argtypes = [wintypes.HINSTANCE, ctypes.c_void_p, wintypes.UINT, ctypes.c_int, ctypes.c_int, wintypes.UINT]
user32.LoadImageW.restype = wintypes.HANDLE
user32.DestroyIcon.argtypes = [wintypes.HICON]
user32.GetIconInfo.argtypes = [wintypes.HICON, ctypes.c_void_p]
user32.GetIconInfo.restype = wintypes.BOOL
user32.PrintWindow.argtypes = [wintypes.HWND, wintypes.HDC, wintypes.UINT]
user32.PrintWindow.restype = wintypes.BOOL
user32.RegisterWindowMessageW.argtypes = [wintypes.LPCWSTR]
user32.RegisterWindowMessageW.restype = wintypes.UINT
user32.GetDC.argtypes = [wintypes.HWND]
user32.GetDC.restype = wintypes.HDC
user32.ReleaseDC.argtypes = [wintypes.HWND, wintypes.HDC]
gdi32.CreateCompatibleDC.argtypes = [wintypes.HDC]
gdi32.CreateCompatibleDC.restype = wintypes.HDC
gdi32.DeleteDC.argtypes = [wintypes.HDC]
gdi32.SelectObject.argtypes = [wintypes.HDC, wintypes.HGDIOBJ]
gdi32.SelectObject.restype = wintypes.HGDIOBJ
gdi32.DeleteObject.argtypes = [wintypes.HGDIOBJ]
gdi32.CreateDIBSection.argtypes = [wintypes.HDC, ctypes.c_void_p, wintypes.UINT, ctypes.POINTER(ctypes.c_void_p), wintypes.HANDLE, wintypes.DWORD]
gdi32.CreateDIBSection.restype = wintypes.HBITMAP
gdi32.GetDIBits.argtypes = [wintypes.HDC, wintypes.HBITMAP, wintypes.UINT, wintypes.UINT, ctypes.c_void_p, ctypes.c_void_p, wintypes.UINT]
gdi32.GetDIBits.restype = ctypes.c_int
gdi32.GetObjectW.argtypes = [wintypes.HGDIOBJ, ctypes.c_int, ctypes.c_void_p]
gdi32.GetObjectW.restype = ctypes.c_int
kernel32.LoadLibraryExW.argtypes = [wintypes.LPCWSTR, wintypes.HANDLE, wintypes.DWORD]
kernel32.LoadLibraryExW.restype = wintypes.HMODULE
kernel32.FreeLibrary.argtypes = [wintypes.HMODULE]
kernel32.CreateToolhelp32Snapshot.argtypes = [wintypes.DWORD, wintypes.DWORD]
kernel32.CreateToolhelp32Snapshot.restype = wintypes.HANDLE
kernel32.CloseHandle.argtypes = [wintypes.HANDLE]

WM_CLOSE, WM_GETICON, WM_QUERYENDSESSION, WM_ENDSESSION, WM_COMMAND = 0x0010, 0x007F, 0x0011, 0x0016, 0x0111
ICON_SMALL, ICON_BIG, ICON_SMALL2 = 0, 1, 2
GCLP_HICON, GCLP_HICONSM = -14, -34
TRAY_CALL = 0x8000 + 0x60
WM_LBUTTONUP, WM_RBUTTONUP = 0x0202, 0x0205
TRAY_SHOW, TRAY_MUTE, TRAY_LEAVE, TRAY_QUIT = 1, 2, 3, 4
SW_SHOWNOACTIVATE, SW_MAXIMIZE, SW_RESTORE = 4, 3, 9
PW_RENDERFULLCONTENT = 2
CARDS = "Krew notifications"


def check(what, good, more=""):
    print(("ok    " if good else "WRONG ") + what + ("" if good else f"   {more}"))
    if not good:
        failed.append(what)


def skip(what, why):
    print(f"skip  {what}   {why}")
    skipped.append(what)


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def until(what, seconds):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        got = what()
        if got:
            return got
        time.sleep(0.03)
    return None


def windows_of(pid):
    out = []

    def look(hwnd, _):
        p = wintypes.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(p))
        if p.value == pid:
            cls = ctypes.create_unicode_buffer(256)
            txt = ctypes.create_unicode_buffer(256)
            user32.GetClassNameW(hwnd, cls, 256)
            user32.GetWindowTextW(hwnd, txt, 256)
            r = wintypes.RECT()
            user32.GetWindowRect(hwnd, ctypes.byref(r))
            out.append({"hwnd": int(hwnd), "class": cls.value, "title": txt.value, "visible": bool(user32.IsWindowVisible(hwnd)), "rect": (r.left, r.top, r.right, r.bottom)})
        return True

    cb = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)(look)
    user32.EnumWindows(cb, 0)
    return out


def covered(hwnd):
    """Whether one other window covers all of this one. Which one is nobody's business."""
    mine, other = wintypes.RECT(), wintypes.RECT()
    user32.GetWindow.restype = wintypes.HWND
    user32.GetWindow.argtypes = [wintypes.HWND, wintypes.UINT]
    user32.GetWindowLongW.argtypes = [wintypes.HWND, ctypes.c_int]
    user32.GetWindowRect(hwnd, ctypes.byref(mine))
    over = user32.GetWindow(hwnd, 3)
    while over:
        if user32.IsWindowVisible(over) and not user32.IsIconic(over) and not user32.GetWindowLongW(over, -20) & 0x80020:
            user32.GetWindowRect(over, ctypes.byref(other))
            if other.left <= mine.left + 8 and other.top <= mine.top + 8 and other.right >= mine.right - 8 and other.bottom >= mine.bottom - 8:
                return True
        over = user32.GetWindow(over, 3)
    return False


def main_window(pid):
    for w in windows_of(pid):
        if w["class"] == "BloodUiWindowClass" and w["title"] == "Krew":
            return w
    return None


def ui_window(pid):
    """The program's window whatever its title says."""
    for w in windows_of(pid):
        if w["class"] == "BloodUiWindowClass" and w["title"] != CARDS:
            return w
    return None


def cards_window(pid):
    for w in windows_of(pid):
        if w["class"] == "BloodUiWindowClass" and w["title"] == CARDS:
            return w
    return None


def tray_window(pid):
    for w in windows_of(pid):
        if w["class"] == "KrewTrayWindow":
            return w
    return None


class ICONINFO(ctypes.Structure):
    _fields_ = [("fIcon", wintypes.BOOL), ("xHotspot", wintypes.DWORD), ("yHotspot", wintypes.DWORD),
                ("hbmMask", wintypes.HBITMAP), ("hbmColor", wintypes.HBITMAP)]


class BITMAP(ctypes.Structure):
    _fields_ = [("bmType", wintypes.LONG), ("bmWidth", wintypes.LONG), ("bmHeight", wintypes.LONG),
                ("bmWidthBytes", wintypes.LONG), ("bmPlanes", wintypes.WORD), ("bmBitsPixel", wintypes.WORD),
                ("bmBits", ctypes.c_void_p)]


class BITMAPINFOHEADER(ctypes.Structure):
    _fields_ = [("biSize", wintypes.DWORD), ("biWidth", wintypes.LONG), ("biHeight", wintypes.LONG),
                ("biPlanes", wintypes.WORD), ("biBitCount", wintypes.WORD), ("biCompression", wintypes.DWORD),
                ("biSizeImage", wintypes.DWORD), ("biXPelsPerMeter", wintypes.LONG), ("biYPelsPerMeter", wintypes.LONG),
                ("biClrUsed", wintypes.DWORD), ("biClrImportant", wintypes.DWORD)]


def icon_picture(hicon):
    """The size and the 32-bit pixels of an icon handle, or None."""
    info = ICONINFO()
    if not hicon or not user32.GetIconInfo(hicon, ctypes.byref(info)):
        return None
    try:
        bm = BITMAP()
        if not gdi32.GetObjectW(info.hbmColor, ctypes.sizeof(bm), ctypes.byref(bm)) or bm.bmWidth <= 0 or bm.bmHeight <= 0:
            return None
        w, h = bm.bmWidth, bm.bmHeight
        bmi = BITMAPINFOHEADER(biSize=ctypes.sizeof(BITMAPINFOHEADER), biWidth=w, biHeight=-h, biPlanes=1, biBitCount=32, biCompression=0)
        buf = (ctypes.c_ubyte * (w * h * 4))()
        dc = user32.GetDC(None)
        lines = gdi32.GetDIBits(dc, info.hbmColor, 0, h, buf, ctypes.byref(bmi), 0)
        user32.ReleaseDC(None, dc)
        if lines != h:
            return None
        return w, h, bytes(buf)
    finally:
        if info.hbmMask:
            gdi32.DeleteObject(info.hbmMask)
        if info.hbmColor:
            gdi32.DeleteObject(info.hbmColor)


def resource_icon(w, h):
    """The icon of the exe's resource 1 at this size, loaded here."""
    mod = kernel32.LoadLibraryExW(app, None, 0x2)  # LOAD_LIBRARY_AS_DATAFILE
    if not mod:
        return None, None
    ic = user32.LoadImageW(mod, 1, 1, w, h, 0)
    return ic, mod


def capture_window(hwnd, path):
    """This window alone, as PrintWindow draws it, cropped to its title bar."""
    r = wintypes.RECT()
    user32.GetWindowRect(hwnd, ctypes.byref(r))
    w, h = r.right - r.left, r.bottom - r.top
    if w <= 0 or h <= 0:
        return None
    bmi = BITMAPINFOHEADER(biSize=ctypes.sizeof(BITMAPINFOHEADER), biWidth=w, biHeight=-h, biPlanes=1, biBitCount=32, biCompression=0)
    bits = ctypes.c_void_p()
    dc = user32.GetDC(None)
    mem = gdi32.CreateCompatibleDC(dc)
    bmp = gdi32.CreateDIBSection(dc, ctypes.byref(bmi), 0, ctypes.byref(bits), None, 0)
    old = gdi32.SelectObject(mem, bmp) if bmp else None
    ok = bool(bmp) and bool(user32.PrintWindow(hwnd, mem, PW_RENDERFULLCONTENT))
    if bmp:
        gdi32.SelectObject(mem, old)
    if mem:
        gdi32.DeleteDC(mem)
    user32.ReleaseDC(None, dc)
    if not ok:
        if bmp:
            gdi32.DeleteObject(bmp)
        return None
    from PIL import Image
    full = Image.frombuffer("RGB", (w, h), ctypes.string_at(bits, w * h * 4), "raw", "BGRX", 0, 1).copy()
    gdi32.DeleteObject(bmp)
    full.save(os.path.join(shots, "tray-window.png"))
    dpi = user32.GetDpiForWindow(hwnd)
    bar = max(28, min(h, int(round(40 * (dpi if dpi >= 48 else 96) / 96.0))))
    full.crop((0, 0, w, bar)).save(path)
    return path


def children_named(ppid, name):
    """Processes called name whose parent is ppid."""
    out = []

    class ENTRY(ctypes.Structure):
        _fields_ = [("dwSize", wintypes.DWORD), ("cntUsage", wintypes.DWORD), ("th32ProcessID", wintypes.DWORD),
                    ("th32DefaultHeapID", ctypes.c_void_p), ("th32ModuleID", wintypes.DWORD), ("cntThreads", wintypes.DWORD),
                    ("th32ParentProcessID", wintypes.DWORD), ("pcPriClassBase", ctypes.c_long), ("dwFlags", wintypes.DWORD),
                    ("szExeFile", wintypes.WCHAR * 260)]

    snap = kernel32.CreateToolhelp32Snapshot(0x2, 0)
    if snap and snap != ctypes.c_void_p(-1).value:
        e = ENTRY()
        e.dwSize = ctypes.sizeof(e)
        ok = kernel32.Process32FirstW(snap, ctypes.byref(e))
        while ok:
            if e.th32ParentProcessID == ppid and e.szExeFile.lower() == name.lower():
                out.append(int(e.th32ProcessID))
            ok = kernel32.Process32NextW(snap, ctypes.byref(e))
        kernel32.CloseHandle(snap)
    return out


RUN_KEY = r"Software\Microsoft\Windows\CurrentVersion\Run"


def reg_value(name):
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, RUN_KEY) as k:
            return winreg.QueryValueEx(k, name)[0]
    except OSError:
        return None


def reg_delete(name):
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, RUN_KEY, 0, winreg.KEY_SET_VALUE) as k:
            winreg.DeleteValue(k, name)
    except OSError:
        pass


def ui_lines(path):
    try:
        return open(path, encoding="utf-8", errors="replace").read().splitlines()
    except OSError:
        return []


def windows_refuses():
    """Why Windows hands the taskbar to nobody here, asked without Krew; empty when it does."""
    ole = ctypes.WinDLL("ole32")
    guid = lambda t: (ctypes.c_ubyte * 16).from_buffer_copy(uuid.UUID(t).bytes_le)
    ole.CoInitializeEx(None, 2)
    p = ctypes.c_void_p()
    hr = ole.CoCreateInstance(guid("56fdf344-fd6d-11d0-958a-006097c9a090"), None, 1, guid("ea1afb91-9e28-4b86-90e9-9e9f8a5eefaf"), ctypes.byref(p))
    if hr == 0:
        table = ctypes.cast(ctypes.cast(p, ctypes.POINTER(ctypes.c_void_p))[0], ctypes.POINTER(ctypes.c_void_p))
        call = ctypes.WINFUNCTYPE(ctypes.c_long, ctypes.c_void_p)
        hr = call(table[3])(p)
        call(table[2])(p)
    ole.CoUninitialize()
    return f"{hr & 0xffffffff:08x}" if hr else ""


def signed_in(log):
    try:
        return any(json.loads(l).get("gateway") == 2 for l in open(log) if l.strip())
    except (OSError, ValueError):
        return False


class NOTIFYICONIDENTIFIER(ctypes.Structure):
    _fields_ = [("cbSize", wintypes.DWORD), ("hWnd", wintypes.HWND), ("uID", wintypes.UINT), ("guidItem", ctypes.c_byte * 16)]


def in_notification_area(tray_hwnd):
    nid = NOTIFYICONIDENTIFIER(cbSize=ctypes.sizeof(NOTIFYICONIDENTIFIER), hWnd=tray_hwnd, uID=1)
    r = wintypes.RECT()
    hr = shell32.Shell_NotifyIconGetRect(ctypes.byref(nid), ctypes.byref(r))
    return hr == 0, hr, (r.left, r.top, r.right, r.bottom)


class Run:
    """One start of Krew with folders, a tray name and a server of its own."""

    def __init__(self, name, port, extra=None, extra_env=None, args=None):
        self.name = name
        self.pid = None
        self.p = None
        self.said = None
        self.args = list(args or [])
        self.extra_env = dict(extra_env or {})
        self.home = os.path.join(work.name, name)
        self.config = os.path.join(self.home, "config")
        self.cache = os.path.join(self.home, "cache")
        self.user = os.path.join(self.home, "user")
        self.run_dir = os.path.join(self.home, "run")
        for d in (self.config, self.cache, self.user, self.run_dir):
            os.makedirs(d, exist_ok=True)
        if extra:
            extra(os.path.join(self.config, "krew"))
        os.makedirs(os.path.join(self.config, "krew"), exist_ok=True)
        self.tag = f"tray-{os.getpid()}-{name}"
        drop = {"KREW_TOKEN", "KREW_AV", "KREW_AV_TEST", "KREW_AV_LOG", "KREW_AV_TEST_WINDOW", "KREW_TEST_SERVER",
                "KREW_TEST_TRAY", "KREW_TEST_TASKBAR", "KREW_TEST_UI", "KREW_TEST_CHIME", "KREW_TEST_RUN", "DBUS_SESSION_BUS_ADDRESS", "DISPLAY", "WAYLAND_DISPLAY", "PULSE_SERVER", "PIPEWIRE_REMOTE",
                "KREW_AV_TEST_PORTAL", "KREW_AV_TEST_SINK", "APPDATA", "LOCALAPPDATA", "USERPROFILE", "HOME", "TEMP", "TMP",
                "PROGRAMFILES", "PROGRAMFILES(X86)", "XDG_RUNTIME_DIR", "XDG_CONFIG_HOME", "XDG_CACHE_HOME", "XDG_DOWNLOAD_DIR"}
        env = {k: v for k, v in os.environ.items() if k.upper() not in drop}
        env.update(APPDATA=self.config, LOCALAPPDATA=self.cache, USERPROFILE=self.user, HOME=self.user, TEMP=self.run_dir, TMP=self.run_dir,
                   PROGRAMFILES=os.path.join(self.home, "no-browser"), **{"PROGRAMFILES(X86)": os.path.join(self.home, "no-browser")})
        env.update(KREW_AV=helper, KREW_AV_TEST="1", KREW_AV_LOG="1", KREW_TEST_SERVER=f"127.0.0.1:{port}",
                   KREW_TEST_TRAY=self.tag, KREW_TOKEN="test-token", KREW_TIMES="1", TZ="Asia/Kolkata")
        env.update(self.extra_env)
        self.env = env

    def launch(self):
        si = subprocess.STARTUPINFO()
        si.dwFlags |= subprocess.STARTF_USESHOWWINDOW
        si.wShowWindow = SW_SHOWNOACTIVATE
        self.said = open(os.path.join(self.home, "said.txt"), "ab")
        self.p = subprocess.Popen([app, *self.args], env=self.env, cwd=self.home, stdout=subprocess.DEVNULL, stderr=self.said, startupinfo=si)
        self.pid = self.p.pid
        return self.p

    def stop(self):
        if self.p and self.p.poll() is None:
            self.p.kill()
            self.p.wait()
        if self.said:
            self.said.close()

    def open_main(self, seconds=12):
        w = until(lambda: (lambda m: m if m and m["visible"] else None)(main_window(self.p.pid)), seconds)
        self.pid = self.p.pid
        return w

    def tray(self):
        return tray_window(self.p.pid)

    def said_text(self):
        try:
            return open(os.path.join(self.home, "said.txt"), "rb").read().decode("utf-8", "replace")[-1200:]
        except OSError:
            return ""


def picture_of(hwnd):
    """What stands in a window, with how much of it is there, as PrintWindow draws it."""
    r = wintypes.RECT()
    user32.GetWindowRect(hwnd, ctypes.byref(r))
    w, h = r.right - r.left, r.bottom - r.top
    bmi = BITMAPINFOHEADER(biSize=ctypes.sizeof(BITMAPINFOHEADER), biWidth=w, biHeight=-h, biPlanes=1, biBitCount=32, biCompression=0)
    bits = ctypes.c_void_p()
    dc = user32.GetDC(None)
    mem = gdi32.CreateCompatibleDC(dc)
    bmp = gdi32.CreateDIBSection(dc, ctypes.byref(bmi), 0, ctypes.byref(bits), None, 0)
    old = gdi32.SelectObject(mem, bmp)
    ok = user32.PrintWindow(hwnd, mem, PW_RENDERFULLCONTENT)
    from PIL import Image
    im = Image.frombuffer("RGBA", (w, h), ctypes.string_at(bits, w * h * 4), "raw", "BGRA", 0, 1).copy() if ok else None
    gdi32.SelectObject(mem, old)
    gdi32.DeleteObject(bmp)
    gdi32.DeleteDC(mem)
    user32.ReleaseDC(None, dc)
    return im


def processor_ms(pid):
    """How long a program has kept the processor busy."""
    kernel32.OpenProcess.restype = wintypes.HANDLE
    h = kernel32.OpenProcess(0x1000, False, pid)
    t = [wintypes.FILETIME() for _ in range(4)]
    kernel32.GetProcessTimes(wintypes.HANDLE(h), *[ctypes.byref(x) for x in t])
    kernel32.CloseHandle(wintypes.HANDLE(h))
    return sum((x.dwHighDateTime << 32 | x.dwLowDateTime) for x in t[2:]) / 10000


def try_cards(port, log, control, runs):
    """The cards for what comes while the window is not in front: with a window beside the clock and never shown."""
    def prefs(cfg):
        os.makedirs(cfg, exist_ok=True)
        json.dump({"keep": True, "keep_told": True, "place": 2000, "last": {"2000": "2001"}}, open(os.path.join(cfg, "prefs.json"), "w"))

    r = Run("cards", port, prefs, args=["--hidden"])
    runs.append(r)
    r.launch()
    check("cards: signs in", until(lambda: signed_in(log), 12), r.said_text())
    time.sleep(1.5)
    check("cards: no window for them while there is nothing to tell", cards_window(r.pid) is None)
    before = processor_ms(r.pid)
    time.sleep(4)
    quiet = (processor_ms(r.pid) - before) / 4
    front = user32.GetForegroundWindow()
    mention = {"mentions": [{"id": "1000001", "username": "me", "global_name": "Me", "discriminator": "0"}]}
    t0 = time.monotonic()
    control({"say": "hey <@1000001>, the **lamp** is gone again", "in": "2001", "with": mention})
    w = until(lambda: (lambda c: c if c and c["visible"] else None)(cards_window(r.pid)), 5)
    check(f"cards: a mention puts one there ({(time.monotonic() - t0) * 1000:.0f} ms)", w is not None, (windows_of(r.pid), r.said_text()))
    if not w:
        return
    hwnd = w["hwnd"]
    user32.GetWindowLongW.argtypes = [wintypes.HWND, ctypes.c_int]
    style = user32.GetWindowLongW(hwnd, -20)
    check("cards: over the others, without a taskbar button and without taking the keyboard", style & 0x08000088 == 0x08000088, hex(style))
    check("cards: whoever had the keyboard still has it", user32.GetForegroundWindow() in (front, 0) or user32.GetForegroundWindow() != hwnd)
    check("cards: a test's stand off the screen", until(lambda: cards_window(r.pid)["rect"][0] < -20000, 2), w["rect"])
    time.sleep(0.6)

    def part():
        box = wintypes.RECT()
        user32.GetWindowRgnBox.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.RECT)]
        kind = user32.GetWindowRgnBox(hwnd, ctypes.byref(box))
        return box.bottom - box.top if kind else None

    scale = user32.GetDpiForWindow(hwnd) / 96
    w = cards_window(r.pid) or w
    all_of_it = w["rect"][3] - w["rect"][1]
    one = part()
    check("cards: beside the card the mouse goes to what lies below", one is not None and one < all_of_it * 0.35, (one, all_of_it))
    colours = lambda im: len(im.convert("RGB").crop((0, im.height - int(100 * scale), im.width, im.height)).getcolors(1 << 24) or [])
    until(lambda: (lambda im: im and colours(im) > 200)(picture_of(hwnd)), 3)
    im = picture_of(hwnd)
    if im:
        im.save(os.path.join(shots, "card-window.png"))
        check("cards: around it there is nothing", im.getpixel((2, 2))[:3] == (0, 0, 0), im.getpixel((2, 2)))
        check("cards: the card is drawn", colours(im) > 200, colours(im))
    before = processor_ms(r.pid)
    time.sleep(3)
    with_one = (processor_ms(r.pid) - before) / 3
    control({"say": "are you there", "in": "3001"})
    time.sleep(0.1)
    for i in range(40):
        control({"say": f"<@1000001> number {i}", "in": "2001", "with": mention})
    time.sleep(0.8)
    until(lambda: one < (part() or 0), 3)
    two = part() or 0
    check("cards: forty messages in a moment are one card that counts, beside the other", one < two < one * 2.6 and len([c for c in windows_of(r.pid) if c["title"] == CARDS]) == 1, (one, two))
    im = picture_of(hwnd)
    if im:
        im.save(os.path.join(shots, "card-window-two.png"))
    # The middle button puts the lowest away.
    at = lambda x, y: (int(y * scale) << 16) | int(x * scale)
    low = all_of_it / scale - 60
    user32.PostMessageW(hwnd, 0x0200, 0, at(200, low))
    user32.PostMessageW(hwnd, 0x0207, 0x10, at(200, low))
    user32.PostMessageW(hwnd, 0x0208, 0, at(200, low))
    # The mouse is gone again; the other card would open under it.
    time.sleep(0.1)
    user32.PostMessageW(hwnd, 0x02A3, 0, 0)
    check("cards: the middle button puts one away", until(lambda: cards_window(r.pid) is None or (part() or 0) < two - 40, 2), part())
    if cards_window(r.pid):
        user32.PostMessageW(hwnd, 0x02A3, 0, 0)
    check("cards: the last one goes by itself, and its window with it", until(lambda: cards_window(r.pid) is None, 12))
    check("cards: the window itself was never shown", not (ui_window(r.pid) or {"visible": True})["visible"])
    time.sleep(1)
    before = processor_ms(r.pid)
    time.sleep(4)
    after = (processor_ms(r.pid) - before) / 4
    print(f"      of the processor in a second: {quiet:.1f} ms before, {with_one:.1f} ms with a card, {after:.1f} ms afterwards")
    check("cards: afterwards it costs what it did before", after < quiet + 6, (quiet, after))


def try_badge(port, log, control, runs):
    """The taskbar is not there at first: made up, so that it is the same on every computer."""
    ui = os.path.join(work.name, "badge-ui.txt")
    rn = Run("badge", port, extra_env={"KREW_TEST_UI": ui, "KREW_TEST_RUN": f"krew-badge-{os.getpid()}", "KREW_TEST_TASKBAR": "3"}, args=["--hidden"])
    runs.append(rn)
    seen = lambda: sum('"gateway": 2' in l for l in open(log)) if os.path.exists(log) else 0
    before = seen()
    rn.launch()
    check("late taskbar: signs in", until(lambda: seen() > before, 15), rn.said_text())
    time.sleep(0.5)
    control({"say": "hey <@1000001>", "in": "2001", "with": {"mentions": [{"id": "1000001", "username": "me", "global_name": "Me", "discriminator": "0"}]}})
    put = lambda: [l for l in ui_lines(ui) if l.startswith("overlay 1 mention ") and l.endswith("hr=00000000")]
    check("late taskbar: the badge comes when the taskbar does", until(put, 9), ui_lines(ui)[-10:])
    lines = [l for l in ui_lines(ui) if l.startswith("overlay") or l.startswith("taskbar")]
    check("late taskbar: it was tried after half a second, one and two", [l for l in lines if "again" in l] == [f"overlay again in {n}" for n in (500, 1000, 2000)] and sum(l.startswith("taskbar door hr=80004005") for l in lines) == 3, lines)
    check("late taskbar: the badge is red with white ink", bool(put()) and " red=0 " not in put()[0] and " white=0 " not in put()[0], put())
    time.sleep(1.2)
    check("late taskbar: and that was the last try", ui_lines(ui)[-1].startswith("overlay again") is False and len(put()) == 1, ui_lines(ui)[-4:])


def try_sight(port, runs):
    """While another window has the keyboard: what one sees through never counts as hiding the window, for then streams and all else in it would
    stand still in plain sight. What does hide it still does."""
    r = Run("sight", port)
    runs.append(r)
    r.launch()
    w = r.open_main()
    check("sight: opens its window", w is not None, r.said_text())
    if not w:
        return
    hwnd = w["hwnd"]
    told = lambda: [l for l in open(os.path.join(r.home, "said.txt"), encoding="utf-8", errors="replace") if "sight" in l]
    unseen = lambda: bool(told()) and "out of sight" in told()[-1]
    user32.CreateWindowExW.restype = wintypes.HWND
    user32.CreateWindowExW.argtypes = [wintypes.DWORD, wintypes.LPCWSTR, wintypes.LPCWSTR, wintypes.DWORD] + [ctypes.c_int] * 4 + [wintypes.HWND, wintypes.HMENU, wintypes.HINSTANCE, wintypes.LPVOID]
    user32.SetWindowRgn.argtypes = [wintypes.HWND, wintypes.HANDLE, wintypes.BOOL]
    gdi32.CreateRectRgn.restype = wintypes.HANDLE
    dwm = ctypes.WinDLL("dwmapi")
    rect = wintypes.RECT()
    user32.GetWindowRect(hwnd, ctypes.byref(rect))
    x, y, wide, high = rect.left - 8, rect.top - 8, rect.right - rect.left + 16, rect.bottom - rect.top + 16
    # The keyboard goes to a small window of ours, as it does to a game on another screen. It is ordinary, so it is not in the way.
    small = user32.CreateWindowExW(0, "Static", "", 0x90000000, 0, 0, 40, 40, None, None, None, None)
    user32.SetForegroundWindow(wintypes.HWND(small))
    if not until(lambda: user32.GetForegroundWindow() != hwnd, 3):
        skip("sight: overlays", "Windows left the keyboard with Krew, and then it counts as seen")
        user32.DestroyWindow(wintypes.HWND(small))
        return
    TOPMOST, TOOL, NOACTIVATE, BARE = 0x8, 0x80, 0x08000000, 0x00200000

    def corner(h):
        user32.SetWindowRgn(h, gdi32.CreateRectRgn(0, 0, 60, 30), True)

    def glass(h):
        dwm.DwmExtendFrameIntoClientArea(h, (ctypes.c_int * 4)(-1, -1, -1, -1))

    # name, extended style, what is done to it, whether it hides the window
    kinds = [("one drawn by the graphics card with light through it", TOPMOST | TOOL | NOACTIVATE | BARE, None, False),
             ("one of glass, always on top", TOPMOST | TOOL | NOACTIVATE, glass, False),
             ("one cut to a corner", NOACTIVATE, corner, False),
             ("an ordinary window", NOACTIVATE, None, True)]
    for name, ex, more, hides in kinds:
        # Krew first of all ordinary windows, then the other one above it.
        user32.SetWindowPos(hwnd, wintypes.HWND(0), 0, 0, 0, 0, 0x13)
        until(lambda: not unseen(), 4)
        over = wintypes.HWND(user32.CreateWindowExW(ex, "Static", "", 0x80000000, x, y, wide, high, None, None, None, None))
        if more:
            more(over)
        user32.SetWindowPos(over, wintypes.HWND(-1 if ex & TOPMOST else 0), 0, 0, 0, 0, 0x53)
        try:
            # Idle it looks every ten seconds.
            gone = bool(until(unseen, 12))
            check(f"sight: {name} {'hides it' if hides else 'does not hide it'}", gone == hides and user32.GetForegroundWindow() != hwnd, told()[-2:])
        finally:
            user32.DestroyWindow(over)
    user32.DestroyWindow(wintypes.HWND(small))
    # Another Krew beside them would take time from what is tried next, and show the same cards.
    r.stop()


def main():
    port, log = free_port(), os.path.join(work.name, "fake.log")
    server = subprocess.Popen([sys.executable, os.path.join(here, "fake_discord.py"), str(port), log], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    for _ in range(100):
        try:
            socket.create_connection(("127.0.0.1", port), 0.1).close()
            break
        except OSError:
            time.sleep(0.05)

    def control(order):
        req = urllib.request.Request(f"http://127.0.0.1:{port}/control", json.dumps(order).encode())
        urllib.request.urlopen(req, timeout=3).read()

    runs = []
    try:
        only = sys.argv[3:]
        if only in ([], ["sight"]):
            try_sight(port, runs)
        if only in ([], ["cards"]):
            try_cards(port, log, control, runs)
        if only in ([], ["badge"]):
            try_badge(port, log, control, runs)
        for r in runs:
            r.stop()
        if only:
            sys.exit(1 if failed else 0)
        # ---- closing leaves it beside the clock, the icon is the exe's, a second start brings it back ----
        r = Run("keep", port)
        runs.append(r)
        r.launch()
        start = time.monotonic()
        w = r.open_main()
        check("keep: opens its window", w is not None, r.said_text())
        if not w:
            return
        hwnd = w["hwnd"]
        tr = until(lambda: r.tray(), 3)
        check(f"keep: window is there after {time.monotonic() - start:.1f} s with the icon beside the clock", tr is not None, windows_of(r.pid))
        if tr:
            until(lambda: in_notification_area(tr["hwnd"])[0], 6)
            ok, hr, where = in_notification_area(tr["hwnd"])
            check("keep: the icon is in the notification area", ok, f"Shell_NotifyIconGetRect: 0x{hr & 0xFFFFFFFF:08x}")
            taskbar = user32.RegisterWindowMessageW("TaskbarCreated")
            user32.PostMessageW(tr["hwnd"], taskbar, 0, 0)
            time.sleep(0.25)
            ok2, hr2, where2 = in_notification_area(tr["hwnd"])
            check("keep: the icon is there again after Explorer starts anew", ok2 and r.p.poll() is None, f"Shell_NotifyIconGetRect: 0x{hr2 & 0xFFFFFFFF:08x}")

        # Behind another window, as behind a game, or minimised it stops drawing, and goes on when it can be seen again.
        told = lambda: [l for l in open(os.path.join(r.home, "said.txt"), encoding="utf-8", errors="replace") if "sight" in l]
        # Idle it looks only every ten seconds, since it draws nothing then anyway. SW_SHOWMINNOACTIVE, and back with SW_SHOWNOACTIVATE: after that it has not got the focus.
        user32.ShowWindow(hwnd, 7)
        check("sight: it notices that it is minimised", until(lambda: told() and "out of sight" in told()[-1], 12), told())
        user32.ShowWindow(hwnd, SW_SHOWNOACTIVATE)
        check("sight: and that it is back", until(lambda: told() and "in sight" in told()[-1], 3), told())
        rect = wintypes.RECT()
        user32.GetWindowRect(hwnd, ctypes.byref(rect))
        user32.CreateWindowExW.restype = wintypes.HWND
        user32.CreateWindowExW.argtypes = [wintypes.DWORD, wintypes.LPCWSTR, wintypes.LPCWSTR, wintypes.DWORD] + [ctypes.c_int] * 4 + [wintypes.HWND, wintypes.HMENU, wintypes.HINSTANCE, wintypes.LPVOID]
        # A plain one above it that takes no focus: WS_POPUP | WS_VISIBLE, WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE.
        over = user32.CreateWindowExW(0x08000080, "Static", "", 0x90000000, rect.left - 8, rect.top - 8, rect.right - rect.left + 16, rect.bottom - rect.top + 16, None, None, None, None)
        try:
            noticed = until(lambda: told() and "out of sight" in told()[-1], 12)
            if not noticed and user32.GetForegroundWindow() == hwnd:
                skip("sight: it notices that another window hides it", "Windows gave it the focus, and then it counts as seen")
            else:
                check("sight: it notices that another window hides it", noticed, told())
        finally:
            user32.DestroyWindow(wintypes.HWND(over))
        # Without the focus it may lie under what the desktop had there before; then there is nothing to see again.
        if covered(hwnd):
            user32.SetWindowPos(hwnd, wintypes.HWND(-1), 0, 0, 0, 0, 0x13)
        check("sight: and that it can be seen again", until(lambda: told() and "in sight" in told()[-1], 3), (covered(hwnd), told()))
        user32.SetWindowPos(hwnd, wintypes.HWND(-2), 0, 0, 0, 0, 0x13)

        # The small and the big icon are the exe's resource 1, at the window's DPI.
        dpi = user32.GetDpiForWindow(hwnd)
        small = user32.SendMessageW(hwnd, WM_GETICON, ICON_SMALL, 0) & 0xFFFFFFFFFFFFFFFF
        big = user32.SendMessageW(hwnd, WM_GETICON, ICON_BIG, 0) & 0xFFFFFFFFFFFFFFFF
        small2 = user32.SendMessageW(hwnd, WM_GETICON, ICON_SMALL2, 0) & 0xFFFFFFFFFFFFFFFF
        cls_small = user32.GetClassLongPtrW(hwnd, GCLP_HICONSM) & 0xFFFFFFFFFFFFFFFF
        cls_big = user32.GetClassLongPtrW(hwnd, GCLP_HICON) & 0xFFFFFFFFFFFFFFFF
        check("icon: the window has a small and a big icon", small != 0 and big != 0 and small != big, (hex(small), hex(big)))
        check("icon: the class has the same small and big icon", cls_small == small and cls_big == big, (hex(cls_small), hex(cls_big)))
        for what, ic, mx, my in (("small", small, 49, 50), ("big", big, 11, 12)):
            pic = icon_picture(ic)
            if not pic:
                check(f"icon: the {what} icon can be read", False, hex(ic))
                continue
            ww, hh, pixels = pic
            want_w, want_h = user32.GetSystemMetricsForDpi(mx, dpi), user32.GetSystemMetricsForDpi(my, dpi)
            check(f"icon: the {what} icon has the window's DPI size ({ww}x{hh} at {dpi})",
                  ww == want_w and hh == want_h, (ww, hh, want_w, want_h, dpi))
            res, mod = resource_icon(ww, hh)
            same = res is not None and icon_picture(res) == pic
            check(f"icon: the {what} icon is the exe's own, as resource 1 at {ww}x{hh}", same)
            if res:
                user32.DestroyIcon(res)
            if mod:
                kernel32.FreeLibrary(mod)
        shot = capture_window(hwnd, os.path.join(shots, "tray-titlebar.png"))
        check("icon: a picture of the title bar was taken", shot is not None, os.path.join(shots, "tray-titlebar.png"))

        # A close hides the window and leaves the program running.
        rect_before = w["rect"]
        user32.PostMessageW(hwnd, WM_CLOSE, 0, 0)
        hidden = until(lambda: not (main_window(r.pid) or {}).get("visible", True), 3)
        time.sleep(0.4)
        check("close: the window hides and the program lives", hidden is not None and r.p.poll() is None, (r.p.poll(), main_window(r.pid), r.said_text()))

        # A second copy ends by itself and shows the window that was running.
        lines_before = [json.loads(l) for l in open(log) if l.strip()]
        r2 = subprocess.Popen([app], env=r.env, cwd=r.home, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        t0 = time.monotonic()
        try:
            code = r2.wait(timeout=3.0)
            took = time.monotonic() - t0
            check(f"second start: it ends by itself within 3 s ({took:.2f} s)", code == 0, code)
        except subprocess.TimeoutExpired:
            r2.kill()
            r2.wait()
            check("second start: it ends by itself within 3 s", False, "still running")
        back = until(lambda: (main_window(r.pid) or {}).get("visible") and main_window(r.pid), 3)
        check("second start: the running window is back, where it was", back is not None and back["rect"] == rect_before, (back and back["rect"], rect_before))
        time.sleep(0.3)
        lines_after = [json.loads(l) for l in open(log) if l.strip()]
        new_calls = [l for l in lines_after[len(lines_before):] if "call" in l or l.get("gateway") == 2]
        check("second start: it asks Discord nothing (no token is handed over)", len(new_calls) == 0, new_calls[:2])

        # A left click on the icon brings the window back, also when it was maximised.
        user32.ShowWindow(hwnd, SW_MAXIMIZE)
        until(lambda: bool(user32.IsZoomed(hwnd)), 2)
        user32.PostMessageW(hwnd, WM_CLOSE, 0, 0)
        until(lambda: not (main_window(r.pid) or {}).get("visible", True), 3)
        time.sleep(0.3)
        tr = r.tray()
        if tr:
            user32.PostMessageW(tr["hwnd"], TRAY_CALL, 1, WM_LBUTTONUP)
            shown = until(lambda: (main_window(r.pid) or {}).get("visible") and main_window(r.pid), 3)
            check("tray: a left click brings the window back in front", shown is not None, main_window(r.pid))
            check("tray: a maximised window comes back maximised", bool(user32.IsZoomed(hwnd)), main_window(r.pid))
        else:
            check("tray: a left click brings the window back in front", False, "no tray window")

        # A call that rings starts the helper beside it; quitting from the menu leaves none behind.
        control({"event": "CALL_UPDATE", "d": {"channel_id": "3001", "ringing": ["1000001"], "voice_states": []}})
        av = until(lambda: children_named(r.pid, "krew-av.exe"), 6)
        if av:
            print(f"ok    call: the helper runs beside the program (pid {av[0]})")
        else:
            skip("call: the helper starts when a call rings", "it did not start; the quit check has none to leave")
        user32.ShowWindow(hwnd, SW_RESTORE)
        user32.PostMessageW(hwnd, WM_CLOSE, 0, 0)
        until(lambda: not (main_window(r.pid) or {}).get("visible", True), 2)
        tr = r.tray()
        if tr:
            user32.PostMessageW(tr["hwnd"], WM_COMMAND, TRAY_QUIT, 0)
            t0 = time.monotonic()
            try:
                code = r.p.wait(timeout=5.0)
                check(f"quit: the menu's Quit ends the program within 5 s ({time.monotonic() - t0:.2f} s)", code == 0, (code, r.said_text()))
            except subprocess.TimeoutExpired:
                check("quit: the menu's Quit ends the program within 5 s", False, r.said_text())
            # It goes when the program is gone; on a busy computer that takes a moment.
            t0 = time.monotonic()
            until(lambda: not children_named(r.pid, "krew-av.exe"), 5)
            left = children_named(r.pid, "krew-av.exe")
            check(f"quit: no helper of its own is left behind ({time.monotonic() - t0:.1f} s)", not left, left)
        else:
            check("quit: the menu's Quit ends the program", False, "no tray window")
        check("quit: the icon beside the clock is gone", until(lambda: tray_window(r.pid) is None, 3) is not None or r.p.poll() is not None)

        # ---- with the setting off, closing ends it as before ----
        r0 = Run("off", port, lambda cfg: (os.makedirs(cfg, exist_ok=True), open(os.path.join(cfg, "prefs.json"), "w").write('{"keep":false,"keep_told":true}\n')))
        runs.append(r0)
        r0.launch()
        w0 = r0.open_main()
        check("off: opens its window with the setting off", w0 is not None, r0.said_text())
        if w0:
            user32.PostMessageW(w0["hwnd"], WM_CLOSE, 0, 0)
            try:
                code = r0.p.wait(timeout=5.0)
                check("off: closing ends the program", code == 0, (code, r0.said_text()))
            except subprocess.TimeoutExpired:
                check("off: closing ends the program", False, r0.said_text())

        # ---- --hidden, the badge, the flash, the tray dot and a message's sound without the helper ----
        notice_name = f"krew-tray-{os.getpid()}"
        reg_delete(notice_name)
        ui = os.path.join(work.name, "notice-ui.txt")
        wave = os.path.join(work.name, "notice-wave")

        def notice_prefs(cfg):
            os.makedirs(cfg, exist_ok=True)
            json.dump({"keep": True, "keep_told": True, "place": 2000, "last": {"2000": "2001"}}, open(os.path.join(cfg, "prefs.json"), "w"))

        rn = Run("notice", port, notice_prefs, extra_env={"KREW_TEST_UI": ui, "KREW_TEST_CHIME": wave, "KREW_TEST_RUN": notice_name, "KREW_TEST_TRAY_LATE": "1"}, args=["--hidden"])
        runs.append(rn)
        rn.launch()
        hidden_w = until(lambda: ui_window(rn.p.pid), 12)
        now_w = ui_window(rn.p.pid)
        check("hidden: the window is made and not shown", hidden_w is not None and now_w is not None and not now_w["visible"], (now_w and now_w["visible"], rn.said_text()))
        check("hidden: the icon beside the clock is there", until(lambda: rn.tray(), 4) is not None)
        # Explorer did not answer the first time, as may be right after signing in to Windows: without the icon nobody could reach a hidden Krew.
        check("hidden: the icon comes when Explorer was too busy at first", until(lambda: rn.tray() and in_notification_area(rn.tray()["hwnd"])[0], 9))
        check("startup: off by default, read from the registry", until(lambda: "startup 0" in ui_lines(ui), 3), ui_lines(ui)[-6:])
        check("hidden: signs in", until(lambda: signed_in(log), 10), rn.said_text())
        time.sleep(0.5)
        # Two messages meant for the user, the second within two seconds: one sound, two mentions.
        mention = {"mentions": [{"id": "1000001", "username": "me", "global_name": "Me", "discriminator": "0"}]}
        control({"say": "hey <@1000001>", "in": "2001", "with": mention})
        time.sleep(0.15)
        control({"say": "and again <@1000001>", "in": "2001", "with": mention})
        check("badge: the taskbar button says 2 mentions", until(lambda: any(l.startswith("overlay 2 mentions ") for l in ui_lines(ui)), 5), ui_lines(ui)[-10:])
        shown = [(l, int(l.split("red=")[1].split()[0]), int(l.split("white=")[1].split()[0]), l.split("hr=")[1].split()[0]) for l in ui_lines(ui) if l.startswith("overlay 2 mentions ") and "red=" in l]
        took = lambda: any(" hr=00000000" in l and " red=0 " not in l and " white=0 " not in l for l in ui_lines(ui) if l.startswith("overlay 2 mentions "))
        if not until(took, 1) and (why := windows_refuses()):
            # Not Krew's fault, but it may not give up.
            skip("badge: the taskbar took the icon", f"Windows refuses it to every program here ({why}); " + next((l for l in ui_lines(ui) if l.startswith("taskbar ")), "Krew does not say why"))
            check("badge: Krew says which step was refused, and goes on trying", until(lambda: "overlay again in 2000" in ui_lines(ui), 5) and any(l.startswith("taskbar init hr=") or l.startswith("taskbar create hr=") for l in ui_lines(ui)), ui_lines(ui)[-8:])
        else:
            check("badge: the taskbar took the icon, red with white ink", took(), shown[:2])
        check("flash: a mention while the window is not in front flashes", until(lambda: "flash on" in ui_lines(ui), 2), ui_lines(ui)[-8:])
        check("dot: the icon beside the clock gets the dot", until(lambda: "traydot 1" in ui_lines(ui), 2), ui_lines(ui)[-8:])
        check("dot: the dotted icon is made", until(lambda: "traydot icon ok" in ui_lines(ui), 2), ui_lines(ui)[-8:])
        # The blood in the icon moves for two seconds, and then the program's own icon stands there again.
        still = until(lambda: [l for l in ui_lines(ui) if l.startswith("icon still after ")], 5)
        n = int(still[0].split()[-1]) if still else 0
        check(f"icon: a message moves it, {n} pictures in two seconds, and then it is still", "icon moves" in ui_lines(ui) and 14 <= n <= 25, ui_lines(ui)[-8:])
        big, small = (user32.SendMessageW(ui_window(rn.p.pid)["hwnd"], 0x007F, k, 0) & 0xFFFFFFFFFFFFFFFF for k in (1, 0))
        pic = icon_picture(big)
        res, mod = resource_icon(pic[0], pic[1]) if pic else (None, None)
        check("icon: afterwards the taskbar button has the program's own", pic and res and icon_picture(res) == pic and small != 0, (hex(big), pic and pic[:2]))
        if res:
            user32.DestroyIcon(res)
        if mod:
            kernel32.FreeLibrary(mod)
        # Measured once the card of the message is gone, which moves by itself.
        until(lambda: cards_window(rn.p.pid) is None, 14)
        time.sleep(1)
        lines = len(ui_lines(ui))
        before = processor_ms(rn.p.pid)
        time.sleep(5)
        spent = (processor_ms(rn.p.pid) - before) / 5
        check(f"icon: standing still costs nothing ({spent:.1f} ms of the processor in a second, everything together)", spent < 12 and len(ui_lines(ui)) == lines, ui_lines(ui)[lines:])
        check("sound: a message meant for the user sounds without the helper", until(lambda: "chime message" in ui_lines(ui), 2), ui_lines(ui)[-8:])
        wpath = wave + ".message"
        ok_wave = os.path.exists(wpath) and open(wpath, "rb").read(4) == b"RIFF"
        if ok_wave:
            import struct as _struct
            data = open(wpath, "rb").read()
            size = _struct.unpack_from("<I", data, 40)[0]
            peak = max(abs(x) for x in _struct.unpack_from(f"<{size // 2}h", data, 44)) if size >= 2 else 0
            check("sound: the wave is short, soft and not silence", 8000 < size < 60000 and 100 < peak < 30000, (size, peak))
        else:
            check("sound: the wave is written to the file by the test door", False, wpath)
        time.sleep(0.6)
        chimes = [l for l in ui_lines(ui) if l == "chime message"]
        check("sound: not more than one in two seconds", len(chimes) == 1, chimes)
        trn = rn.tray()
        before_over = sum(1 for l in ui_lines(ui) if l.startswith("overlay 2 mentions "))
        if trn:
            # Explorer starts anew, and the taskbar button itself is made anew.
            user32.PostMessageW(trn["hwnd"], user32.RegisterWindowMessageW("TaskbarCreated"), 0, 0)
            user32.PostMessageW((ui_window(rn.p.pid) or {"hwnd": 0})["hwnd"], user32.RegisterWindowMessageW("TaskbarButtonCreated"), 0, 0)
            again = until(lambda: sum(1 for l in ui_lines(ui) if l.startswith("overlay 2 mentions ")) >= before_over + 2, 4)
            check("badge: put back after Explorer or the taskbar button starts anew", again, ui_lines(ui)[-8:])
        if trn:
            user32.PostMessageW(trn["hwnd"], TRAY_CALL, 1, WM_LBUTTONUP)
            back_vis = until(lambda: (ui_window(rn.p.pid) or {}).get("visible"), 3)
            check("hidden: a left click on the icon shows the window", back_vis, ui_window(rn.p.pid))
            # The window is in front now: the desktop says so with WM_SETFOCUS.
            user32.PostMessageW((ui_window(rn.p.pid) or {"hwnd": 0})["hwnd"], 0x0007, 0, 0)
            check("flash: stops when the window is in front", until(lambda: "flash off" in ui_lines(ui), 3), ui_lines(ui)[-8:])
            check("badge: gone when all is read", until(lambda: "overlay none" in ui_lines(ui), 4), ui_lines(ui)[-8:])
            check("dot: gone from the icon beside the clock too", until(lambda: "traydot 0" in ui_lines(ui), 2), ui_lines(ui)[-8:])
            user32.PostMessageW(trn["hwnd"], WM_COMMAND, TRAY_QUIT, 0)
            try:
                rn.p.wait(timeout=5.0)
            except subprocess.TimeoutExpired:
                pass
        else:
            check("hidden: a left click on the icon shows the window", False, "no tray window")
        reg_delete(notice_name)

        # ---- starting with Windows: read from the registry, written and removed under a name of the test's own ----
        start_name = f"krew-start-{os.getpid()}"
        reg_delete(start_name)
        sui = os.path.join(work.name, "start-ui.txt")
        play = os.path.join(work.name, "start-play.txt")
        # "Start with Windows" is among the habits.
        open(play, "w").write("wait 1500\nclick 40 105\nwait 1500\nkey ctrl+,\nwait 700\npick Habits\nwait 300\npick Start with Windows\nwait 1000\n")
        s_env = dict(rn.env, KREW_TEST_RUN=start_name, KREW_TEST_UI=sui, KREW_TEST_TRAY="")

        def start_once():
            open(sui, "w").close()
            p = subprocess.Popen([app, "--play", play], env=s_env, cwd=rn.home, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            try:
                code = p.wait(timeout=25)
            except subprocess.TimeoutExpired:
                p.kill()
                p.wait()
                code = "timeout"
            return code, ui_lines(sui)

        code, lines = start_once()
        want = f'"{app}" --hidden'
        got = reg_value(start_name)
        check("startup: switched on in the settings writes the quoted program and --hidden", code == 0 and got == want, (code, got, want, lines[-8:]))
        check("startup: the switch was read as off first, and as on after", "startup 0" in lines and "startup 1" in lines, lines[-8:])
        code, lines = start_once()
        check("startup: read as on at the next start, the same switch removes it", code == 0 and reg_value(start_name) is None and "startup 1" in lines and "startup 0" in lines, (code, reg_value(start_name), lines[-8:]))
        reg_delete(start_name)

        # ---- Windows shutting down ends it well and at once ----
        rs = Run("session", port)
        runs.append(rs)
        rs.launch()
        ws = rs.open_main()
        check("session: opens its window", ws is not None, rs.said_text())
        if ws:
            trs = until(lambda: rs.tray(), 3)
            if trs:
                answer = user32.SendMessageW(trs["hwnd"], WM_QUERYENDSESSION, 0, 0)
                check("session: WM_QUERYENDSESSION says yes", answer != 0, answer)
                t0 = time.monotonic()
                user32.PostMessageW(trs["hwnd"], WM_ENDSESSION, 1, 0)
                try:
                    code = rs.p.wait(timeout=5.0)
                    check(f"session: WM_ENDSESSION ends the program within 5 s ({time.monotonic() - t0:.2f} s)", code == 0, (code, rs.said_text()))
                except subprocess.TimeoutExpired:
                    check("session: WM_ENDSESSION ends the program within 5 s", False, rs.said_text())
            else:
                check("session: the tray window is there for the desktop's messages", False, windows_of(rs.pid))
    finally:
        for r in runs:
            r.stop()
        server.kill()
        server.wait()
        # In a virtual environment what was started is a launcher, and the server behind it writes for a moment longer.
        for _ in range(30):
            try:
                work.cleanup()
                break
            except OSError:
                time.sleep(0.1)
    print(f"{len(failed)} wrong, {len(skipped)} skipped; pictures in {shots}")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
