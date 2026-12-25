"""A window of the test's own for screen sharing on Windows: 400x300, left half red, right half blue,
shown without taking the focus. Colours, title, size and a moving bar can be changed."""
import ctypes, os, threading, time
from ctypes import wintypes

user32 = ctypes.WinDLL("user32", use_last_error=True)
gdi32 = ctypes.WinDLL("gdi32", use_last_error=True)
LRESULT = ctypes.c_ssize_t
WNDPROC = ctypes.WINFUNCTYPE(LRESULT, wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM)
class PAINTSTRUCT(ctypes.Structure):
    _fields_ = [("hdc", wintypes.HDC), ("fErase", wintypes.BOOL), ("rcPaint", wintypes.RECT),
                ("fRestore", wintypes.BOOL), ("fIncUpdate", wintypes.BOOL), ("rgbReserved", ctypes.c_byte * 32)]

class MSG(ctypes.Structure):
    _fields_ = [("hwnd", wintypes.HWND), ("message", wintypes.UINT), ("wParam", wintypes.WPARAM), ("lParam", wintypes.LPARAM),
                ("time", wintypes.DWORD), ("pt", wintypes.POINT)]

user32.DefWindowProcW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
user32.DefWindowProcW.restype = LRESULT
user32.CreateWindowExW.argtypes = [wintypes.DWORD, wintypes.LPCWSTR, wintypes.LPCWSTR, wintypes.DWORD,
    ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, wintypes.HWND, wintypes.HMENU, wintypes.HINSTANCE, wintypes.LPVOID]
user32.CreateWindowExW.restype = wintypes.HWND
user32.ShowWindow.argtypes = [wintypes.HWND, ctypes.c_int]
user32.UpdateWindow.argtypes = [wintypes.HWND]
user32.PostMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
user32.DestroyWindow.argtypes = [wintypes.HWND]
user32.UnregisterClassW.argtypes = [wintypes.LPCWSTR, wintypes.HINSTANCE]
user32.GetMessageW.argtypes = [ctypes.POINTER(MSG), wintypes.HWND, wintypes.UINT, wintypes.UINT]
user32.TranslateMessage.argtypes = [ctypes.POINTER(MSG)]
user32.BeginPaint.argtypes = [wintypes.HWND, ctypes.POINTER(PAINTSTRUCT)]
user32.BeginPaint.restype = wintypes.HDC
user32.EndPaint.argtypes = [wintypes.HWND, ctypes.POINTER(PAINTSTRUCT)]
user32.GetClientRect.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.RECT)]
user32.FillRect.argtypes = [wintypes.HDC, ctypes.POINTER(wintypes.RECT), wintypes.HBRUSH]
user32.FillRect.restype = ctypes.c_int
user32.SetTimer.argtypes = [wintypes.HWND, ctypes.c_size_t, wintypes.UINT, ctypes.c_void_p]
user32.SetTimer.restype = ctypes.c_size_t
user32.KillTimer.argtypes = [wintypes.HWND, ctypes.c_size_t]
user32.InvalidateRect.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.RECT), wintypes.BOOL]
gdi32.CreateSolidBrush.argtypes = [wintypes.DWORD]
gdi32.CreateSolidBrush.restype = wintypes.HBRUSH
gdi32.DeleteObject.argtypes = [wintypes.HGDIOBJ]
user32.PostQuitMessage.argtypes = [ctypes.c_int]
user32.DispatchMessageW.argtypes = [ctypes.POINTER(MSG)]
user32.RegisterClassExW.argtypes = [wintypes.LPVOID]
user32.RegisterClassExW.restype = wintypes.WORD
winmm = ctypes.WinDLL("winmm")
winmm.timeBeginPeriod.argtypes = [wintypes.UINT]
winmm.timeEndPeriod.argtypes = [wintypes.UINT]

WM_DESTROY, WM_CLOSE, WM_PAINT, WM_ERASEBKGND, WM_TIMER, WM_PRINTCLIENT = 0x0002, 0x0010, 0x000F, 0x0014, 0x0113, 0x0318
WS_POPUP, WS_VISIBLE = 0x80000000, 0x10000000
WS_EX_NOACTIVATE, WS_EX_LAYERED, WS_EX_TOOLWINDOW = 0x08000000, 0x00080000, 0x00000080
SW_SHOWNOACTIVATE = 4
RED, GREEN, BLUE, YELLOW, WHITE = 0x000000FF, 0x0000FF00, 0x00FF0000, 0x0000FFFF, 0x00FFFFFF  # COLORREF is 0x00BBGGRR
WIDTH, HEIGHT = 400, 300


class _BITMAPINFOHEADER(ctypes.Structure):
    _fields_ = [("biSize", wintypes.DWORD), ("biWidth", wintypes.LONG), ("biHeight", wintypes.LONG),
                ("biPlanes", wintypes.WORD), ("biBitCount", wintypes.WORD), ("biCompression", wintypes.DWORD),
                ("biSizeImage", wintypes.DWORD), ("biXPelsPerMeter", wintypes.LONG), ("biYPelsPerMeter", wintypes.LONG),
                ("biClrUsed", wintypes.DWORD), ("biClrImportant", wintypes.DWORD)]


class _BLENDFUNCTION(ctypes.Structure):
    _fields_ = [("BlendOp", ctypes.c_byte), ("BlendFlags", ctypes.c_byte),
                ("SourceConstantAlpha", ctypes.c_byte), ("AlphaFormat", ctypes.c_byte)]


gdi32.CreateCompatibleDC.argtypes = [wintypes.HDC]
gdi32.CreateCompatibleDC.restype = wintypes.HDC
gdi32.DeleteDC.argtypes = [wintypes.HDC]
gdi32.SelectObject.argtypes = [wintypes.HDC, wintypes.HGDIOBJ]
gdi32.SelectObject.restype = wintypes.HGDIOBJ
gdi32.CreateDIBSection.argtypes = [wintypes.HDC, ctypes.c_void_p, wintypes.UINT, ctypes.POINTER(ctypes.c_void_p), wintypes.HANDLE, wintypes.DWORD]
gdi32.CreateDIBSection.restype = wintypes.HBITMAP
gdi32.BitBlt.argtypes = [wintypes.HDC, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, wintypes.HDC, ctypes.c_int, ctypes.c_int, wintypes.DWORD]
gdi32.BitBlt.restype = wintypes.BOOL
user32.UpdateLayeredWindow.argtypes = [wintypes.HWND, wintypes.HDC, ctypes.POINTER(wintypes.POINT), ctypes.POINTER(wintypes.SIZE),
    wintypes.HDC, ctypes.POINTER(wintypes.POINT), wintypes.COLORREF, ctypes.POINTER(_BLENDFUNCTION), wintypes.DWORD]
user32.UpdateLayeredWindow.restype = wintypes.BOOL


def capture_refused():
    """Why Windows itself lets no window of ours be captured, asked without our helper; "" when it does. The servers of GitHub refuse it."""
    ole, out = ctypes.WinDLL("combase"), ctypes.c_void_p
    class GUID(ctypes.Structure):
        _fields_ = [("a", wintypes.DWORD), ("b", wintypes.WORD), ("c", wintypes.WORD), ("d", ctypes.c_ubyte * 8)]
    def guid(text): return GUID.from_buffer_copy(__import__("uuid").UUID(text).bytes_le)
    item, interop, name = guid("79c3f95b-31f7-4ec2-a464-632ef5d30760"), guid("3628e81b-3cac-4c60-b7f4-23ce0e0c3356"), "Windows.Graphics.Capture.GraphicsCaptureItem"
    ole.WindowsCreateString.argtypes, ole.RoGetActivationFactory.argtypes = [wintypes.LPCWSTR, wintypes.UINT, ctypes.POINTER(out)], [out, ctypes.POINTER(GUID), ctypes.POINTER(out)]
    ole.RoInitialize(1)
    text, factory, got = out(), out(), out()
    ole.WindowsCreateString(name, len(name), ctypes.byref(text))
    hr = ole.RoGetActivationFactory(text, ctypes.byref(interop), ctypes.byref(factory))
    if hr < 0: return f"this Windows has no capture of windows (0x{hr & 0xffffffff:08x})"
    def method(of, at, *kinds): return ctypes.WINFUNCTYPE(ctypes.c_long, out, *kinds)(ctypes.cast(ctypes.cast(of, ctypes.POINTER(out))[0], ctypes.POINTER(out))[at])
    win = TestWindow(title="krew-av capture asked")
    try:
        hr = method(factory, 3, wintypes.HWND, ctypes.POINTER(GUID), ctypes.POINTER(out))(factory, win.hwnd, ctypes.byref(item), ctypes.byref(got))
        if got: method(got, 2)(got)
    finally: win.close(); method(factory, 2)(factory)
    return f"this Windows refuses to capture a window (0x{hr & 0xffffffff:08x})" if hr < 0 else ""


class TestWindow:
    def __init__(self, left=RED, right=BLUE, title="krew-av test window", width=WIDTH, height=HEIGHT,
                 x=80, y=80, animate=False, busy=False, offscreen=False, fps=60):
        self.left, self.right, self.title = left, right, title
        self.width, self.height = width, height
        self.x, self.y = (-4000, 0) if offscreen else (x, y)
        self.animate, self.busy, self.offscreen, self.fps = animate, busy, offscreen, fps
        self.hwnd = None
        self.ready, self.done, self._stop = threading.Event(), threading.Event(), threading.Event()
        self.error = None
        self.thread = threading.Thread(target=self._run_layered if (busy or offscreen) else self._run, daemon=True)
        self.thread.start()
        if not self.ready.wait(10):
            raise RuntimeError("the test window did not appear")
        if self.error:
            raise self.error

    def _run_layered(self):
        """Off-screen or rich-motion layered window: WGC captures it at full rate without covering the desktop."""
        import random
        W, H = self.width, self.height
        class_name = f"krew-av-test-{os.getpid()}-{id(self)}"
        self._proc = WNDPROC(lambda h, m, w, l: user32.DefWindowProcW(h, m, w, l))
        class WNDCLASSEXW(ctypes.Structure):
            _fields_ = [("cbSize", wintypes.UINT), ("style", wintypes.UINT), ("lpfnWndProc", WNDPROC),
                        ("cbClsExtra", ctypes.c_int), ("cbWndExtra", ctypes.c_int), ("hInstance", wintypes.HINSTANCE),
                        ("hIcon", wintypes.HICON), ("hCursor", wintypes.HANDLE), ("hbrBackground", wintypes.HBRUSH),
                        ("lpszMenuName", wintypes.LPCWSTR), ("lpszClassName", wintypes.LPCWSTR), ("hIconSm", wintypes.HICON)]
        wc = WNDCLASSEXW(); wc.cbSize = ctypes.sizeof(wc); wc.lpfnWndProc = self._proc; wc.lpszClassName = class_name
        if not user32.RegisterClassExW(ctypes.byref(wc)):
            self.error = ctypes.WinError(ctypes.get_last_error()); self.ready.set(); return
        ex = WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW
        hwnd = user32.CreateWindowExW(ex, class_name, self.title, WS_POPUP | WS_VISIBLE,
            self.x, self.y, W, H, None, None, None, None)
        if not hwnd:
            self.error = ctypes.WinError(ctypes.get_last_error()); self.ready.set(); return
        # Precompute a rich tiled noise+detail strip so every frame can blit at 60 Hz with minimal CPU.
        pad = 256
        sw, sh = W + pad, H + pad
        src_dc, dst_dc = gdi32.CreateCompatibleDC(None), gdi32.CreateCompatibleDC(None)
        def make_dib(dc, w, h):
            bmi = _BITMAPINFOHEADER(); bmi.biSize = ctypes.sizeof(bmi); bmi.biWidth = w; bmi.biHeight = -h
            bmi.biPlanes = 1; bmi.biBitCount = 32
            bits = ctypes.c_void_p()
            bmp = gdi32.CreateDIBSection(dc, ctypes.byref(bmi), 0, ctypes.byref(bits), None, 0)
            gdi32.SelectObject(dc, bmp)
            return bmp, bits.value
        src_bmp, src_bits = make_dib(src_dc, sw, sh)
        dst_bmp, dst_bits = make_dib(dst_dc, W, H)
        if self.busy:
            # Structured game-like scene: smooth gradients, 32x32 shaded tiles and moving panels that
            # give realistic 2-12 Mbit/s motion at 1440p60 (without being incompressible white noise).
            rng = random.Random(42)
            tile_w, tile_h = 256, 256
            cell = 32
            grid = [[(rng.randrange(50, 210), rng.randrange(50, 210), rng.randrange(50, 210))
                     for _ in range(tile_w // cell)] for _ in range(tile_h // cell)]
            tile_rows = []
            for y in range(tile_h):
                row = bytearray(tile_w * 4)
                gy = y // cell
                ly = y % cell
                for x in range(tile_w):
                    gx = x // cell
                    lx = x % cell
                    r, g, b = grid[gy][gx]
                    shade = ((lx + ly) >> 1) - 16
                    if lx == 0 or ly == 0:
                        r, g, b = (r >> 1), (g >> 1), (b >> 1)
                    row[4 * x] = max(0, min(255, b + shade))
                    row[4 * x + 1] = max(0, min(255, g + shade))
                    row[4 * x + 2] = max(0, min(255, r + shade))
                    row[4 * x + 3] = 255
                tile_rows.append(bytes(row))
            reps = (sw + tile_w - 1) // tile_w + 1
            full_rows = [r * reps for r in tile_rows]
            row_bytes = sw * 4
            for y in range(sh):
                off = ((y // tile_h) * 37 % tile_w) * 4
                src_row = full_rows[y % tile_h][off:off + row_bytes]
                ctypes.memmove(src_bits + y * row_bytes, src_row, row_bytes)
        else:
            # Plain left/right split colour.
            def bgra(col): return bytes([(col >> 16) & 255, (col >> 8) & 255, col & 255, 255])
            row = bgra(self.left) * (sw // 2) + bgra(self.right) * (sw - sw // 2)
            for y in range(sh):
                ctypes.memmove(src_bits + y * sw * 4, row, sw * 4)
        brushes = [gdi32.CreateSolidBrush(c) for c in (RED, GREEN, BLUE, YELLOW, WHITE)]
        pt_dst, sz, pt_src = wintypes.POINT(self.x, self.y), wintypes.SIZE(W, H), wintypes.POINT(0, 0)
        bf = _BLENDFUNCTION(0, 0, 255, 1)
        SRCCOPY = 0x00CC0020
        gdi32.BitBlt(dst_dc, 0, 0, W, H, src_dc, 0, 0, SRCCOPY)
        user32.UpdateLayeredWindow(hwnd, None, ctypes.byref(pt_dst), ctypes.byref(sz), dst_dc, ctypes.byref(pt_src), 0, ctypes.byref(bf), 2)
        self.hwnd = int(hwnd)
        self.ready.set()
        winmm.timeBeginPeriod(1)
        step = 1.0 / max(1, self.fps)
        nxt = time.monotonic()
        frame = self.drawn = 0
        try:
            while not self._stop.is_set():
                if self.busy or self.animate:
                    self.drawn = frame = frame + 1
                    sx = (frame * 5) % pad
                    sy = (frame * 3) % pad
                    gdi32.BitBlt(dst_dc, 0, 0, W, H, src_dc, sx, sy, SRCCOPY)
                    if self.busy:
                        # Changing high-contrast rectangles across the frame create realistic game motion.
                        for j in range(10):
                            bx = ((frame * (11 + j * 3) + j * 211) % max(1, W - 140))
                            by = ((frame * (7 + j * 2) + j * 137) % max(1, H - 100))
                            rc = wintypes.RECT(bx, by, bx + 140, by + 100)
                            user32.FillRect(dst_dc, ctypes.byref(rc), brushes[(frame // 4 + j) % len(brushes)])
                    user32.UpdateLayeredWindow(hwnd, None, ctypes.byref(pt_dst), ctypes.byref(sz), dst_dc, ctypes.byref(pt_src), 0, ctypes.byref(bf), 2)
                nxt += step
                wait = nxt - time.monotonic()
                if wait > 0:
                    self._stop.wait(wait)
                elif wait < -0.2:
                    nxt = time.monotonic()
        finally:
            winmm.timeEndPeriod(1)
            for b in brushes: gdi32.DeleteObject(b)
            user32.DestroyWindow(hwnd)
            user32.UnregisterClassW(class_name, None)
            gdi32.DeleteObject(src_bmp); gdi32.DeleteObject(dst_bmp)
            gdi32.DeleteDC(src_dc); gdi32.DeleteDC(dst_dc)
            self.done.set()

    def _run(self):
        class_name = f"krew-av-test-{os.getpid()}-{id(self)}"
        left_brush, right_brush = gdi32.CreateSolidBrush(self.left), gdi32.CreateSolidBrush(self.right)
        bar_brush = gdi32.CreateSolidBrush(WHITE)
        def draw(hwnd, dc):
            r = wintypes.RECT()
            user32.GetClientRect(hwnd, ctypes.byref(r))
            half = r.right // 2
            a = wintypes.RECT(0, 0, half, r.bottom)
            b = wintypes.RECT(half, 0, r.right, r.bottom)
            user32.FillRect(dc, ctypes.byref(a), left_brush)
            user32.FillRect(dc, ctypes.byref(b), right_brush)
            if self.animate and r.right > 0:
                width = max(16, r.right // 12)
                span = r.right + width
                x0 = int((int(time.monotonic() * 1000) % 4000) * span / 4000) - width
                bar = wintypes.RECT(max(0, x0), 0, min(r.right, x0 + width), r.bottom)
                if bar.right > bar.left:
                    user32.FillRect(dc, ctypes.byref(bar), bar_brush)
        def proc(hwnd, msg, wparam, lparam):
            if msg == WM_PAINT:
                ps = PAINTSTRUCT()
                dc = user32.BeginPaint(hwnd, ctypes.byref(ps))
                draw(hwnd, dc)
                user32.EndPaint(hwnd, ctypes.byref(ps))
                return 0
            if msg == WM_PRINTCLIENT:
                draw(hwnd, ctypes.c_void_p(wparam))
                return 0
            if msg == WM_TIMER:
                user32.InvalidateRect(hwnd, None, False)
                return 0
            if msg == WM_ERASEBKGND:
                return 1
            if msg == WM_CLOSE:
                user32.DestroyWindow(hwnd)
                return 0
            if msg == WM_DESTROY:
                user32.KillTimer(hwnd, 1)
                user32.PostQuitMessage(0)
                return 0
            return user32.DefWindowProcW(hwnd, msg, wparam, lparam)
        self._proc = WNDPROC(proc)
        class WNDCLASSEXW(ctypes.Structure):
            _fields_ = [("cbSize", wintypes.UINT), ("style", wintypes.UINT), ("lpfnWndProc", WNDPROC),
                        ("cbClsExtra", ctypes.c_int), ("cbWndExtra", ctypes.c_int), ("hInstance", wintypes.HINSTANCE),
                        ("hIcon", wintypes.HICON), ("hCursor", wintypes.HANDLE), ("hbrBackground", wintypes.HBRUSH),
                        ("lpszMenuName", wintypes.LPCWSTR), ("lpszClassName", wintypes.LPCWSTR), ("hIconSm", wintypes.HICON)]
        wc = WNDCLASSEXW()
        wc.cbSize = ctypes.sizeof(wc)
        wc.lpfnWndProc = self._proc
        wc.lpszClassName = class_name
        atom = user32.RegisterClassExW(ctypes.byref(wc))
        if not atom:
            self.error = ctypes.WinError(ctypes.get_last_error())
            self.ready.set()
            return
        hwnd = user32.CreateWindowExW(WS_EX_NOACTIVATE, class_name, self.title,
            WS_POPUP | WS_VISIBLE, self.x, self.y, self.width, self.height, None, None, None, None)
        if not hwnd:
            self.error = ctypes.WinError(ctypes.get_last_error())
            self.ready.set()
            return
        self.hwnd = int(hwnd)
        user32.ShowWindow(hwnd, SW_SHOWNOACTIVATE)
        user32.UpdateWindow(hwnd)
        if self.animate:
            winmm.timeBeginPeriod(1)
            user32.SetTimer(hwnd, 1, 1, None)
        self.ready.set()
        msg = MSG()
        while user32.GetMessageW(ctypes.byref(msg), None, 0, 0) > 0:
            user32.TranslateMessage(ctypes.byref(msg))
            user32.DispatchMessageW(ctypes.byref(msg))
        if self.animate:
            winmm.timeEndPeriod(1)
        user32.UnregisterClassW(class_name, None)
        gdi32.DeleteObject(left_brush)
        gdi32.DeleteObject(right_brush)
        gdi32.DeleteObject(bar_brush)
        self.done.set()

    def close(self):
        self._stop.set()
        if self.hwnd and self.thread.is_alive():
            if not (self.busy or self.offscreen):
                user32.PostMessageW(self.hwnd, WM_CLOSE, 0, 0)
            self.done.wait(5)
        self.thread.join(5)
        self.hwnd = None
