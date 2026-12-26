"""A made-up Overlan service: answers the snapshot request over a named pipe (Windows) or a Unix
socket (Linux). Never the real service, never the real pipe name."""
import json, os, socket, struct, tempfile, threading, time

WINDOWS = os.name == "nt"

if WINDOWS:
    import ctypes
    from ctypes import wintypes
    _k32 = ctypes.WinDLL("kernel32", use_last_error=True)
    _k32.CreateNamedPipeW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, wintypes.DWORD,
                                      wintypes.DWORD, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p]
    _k32.CreateNamedPipeW.restype = wintypes.HANDLE
    _k32.ConnectNamedPipe.argtypes = [wintypes.HANDLE, ctypes.c_void_p]
    _k32.ConnectNamedPipe.restype = wintypes.BOOL
    _k32.ReadFile.argtypes = [wintypes.HANDLE, ctypes.c_void_p, wintypes.DWORD, ctypes.POINTER(wintypes.DWORD), ctypes.c_void_p]
    _k32.ReadFile.restype = wintypes.BOOL
    _k32.WriteFile.argtypes = [wintypes.HANDLE, ctypes.c_void_p, wintypes.DWORD, ctypes.POINTER(wintypes.DWORD), ctypes.c_void_p]
    _k32.WriteFile.restype = wintypes.BOOL
    _k32.FlushFileBuffers.argtypes = [wintypes.HANDLE]
    _k32.CloseHandle.argtypes = [wintypes.HANDLE]
    _k32.DisconnectNamedPipe.argtypes = [wintypes.HANDLE]
    _k32.CancelIoEx.argtypes = [wintypes.HANDLE, ctypes.c_void_p]
    _k32.CreateFileW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p,
                                 wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p]
    _k32.CreateFileW.restype = wintypes.HANDLE


def make_state(me, members, status="connected", network_name="testnet", version="0.23.0", chat_text="SECRET-CHAT-SENTINEL"):
    """`me` is (node_id, name, address); `members` a list of dicts with id, name, address, online, path, rtt, loss, jitter."""
    return {
        "service_version": version, "status": status, "network_name": network_name,
        "me": {"node_id": me[0], "name": me[1], "address": me[2], "role": "member"},
        "transport": "udp", "server_quality": {"rtt_ms": 12, "loss_pct": 0, "jitter_ms": 1},
        "server_address": "203.0.113.9:443", "public_address": "203.0.113.77:40000", "nat_strict": False,
        "members": [{"node_id": m["id"], "name": m["name"], "address": m["address"], "role": "member",
                     "online": m.get("online", True), "last_seen": 1, "hosting": None, "path": m.get("path", "direct"),
                     "quality": {"rtt_ms": m.get("rtt"), "loss_pct": m.get("loss"), "jitter_ms": m.get("jitter", 1)},
                     "server_rtt_ms": 12} for m in members],
        "hosting": None, "chat": [{"id": 7, "from": 99, "from_name": "stranger", "text": chat_text, "at": 1}],
        "problem": None, "update": None, "update_channel": None, "connection": None, "udp_retry_in_secs": None, "reports": False,
    }


class OverlanFake:
    """One made-up service. `state` is what get_state answers; `hello_version` and `garbage` make it misbehave."""
    _n = 0

    def __init__(self, folder=None, state=None, path=None):
        OverlanFake._n += 1
        self.state = state
        self.hello_version = 1
        self.garbage = False          # answer with a line that is not JSON
        self.silent = False           # accept and say nothing
        self.requests = []            # every line a client sent
        self.connections = 0
        self._stop = False
        self._lock = threading.Lock()
        self._conns = []
        if path is None:
            if WINDOWS:
                path = "\\\\.\\pipe\\krew-test-overlan-%d-%d" % (os.getpid(), OverlanFake._n)
            else:
                path = os.path.join(tempfile.gettempdir(), "krew-ovl-%d-%d.sock" % (os.getpid(), OverlanFake._n))
        self.path = path
        if WINDOWS:
            pass
        else:
            try: os.unlink(self.path)
            except OSError: pass
            self._srv = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            self._srv.bind(self.path)
            self._srv.listen(8)
            self._srv.settimeout(0.1)
        self._thread = threading.Thread(target=self._run, daemon=True)
        self._thread.start()

    def set_state(self, state):
        with self._lock:
            self.state = state

    def set_members(self, members):
        with self._lock:
            self.state["members"] = [{"node_id": m["id"], "name": m["name"], "address": m["address"], "role": "member",
                                      "online": m.get("online", True), "last_seen": 1, "hosting": None, "path": m.get("path", "direct"),
                                      "quality": {"rtt_ms": m.get("rtt"), "loss_pct": m.get("loss"), "jitter_ms": m.get("jitter", 1)},
                                      "server_rtt_ms": 12} for m in members]

    def set_status(self, status):
        with self._lock:
            self.state["status"] = status

    def _lines(self, conn):
        """Serves one client: greeting, then one answer per request."""
        try:
            if not self.silent:
                if self.garbage:
                    conn.sendall(b"{not json at all\n")
                else:
                    conn.sendall((json.dumps({"kind": "hello", "version": self.hello_version}) + "\n").encode())
            buf = b""
            while not self._stop:
                chunk = conn.recv(65536)
                if not chunk:
                    break
                buf += chunk
                while b"\n" in buf:
                    line, buf = buf.split(b"\n", 1)
                    if not line:
                        continue
                    with self._lock:
                        self.requests.append(line.decode("utf-8", "replace"))
                    if self.silent:
                        continue
                    try:
                        req = json.loads(line)
                    except ValueError:
                        continue
                    with self._lock:
                        state = json.loads(json.dumps(self.state)) if self.state is not None else None
                    if state is None:
                        ans = {"kind": "response", "id": req.get("id", 0), "response": {"type": "error", "error": {"code": "not_joined", "detail": "x"}}}
                    else:
                        ans = {"kind": "response", "id": req.get("id", 0), "response": {"type": "state", **state}}
                    conn.sendall((json.dumps(ans) + "\n").encode())
        except OSError:
            pass
        finally:
            try: conn.close()
            except OSError: pass

    def _drop(self, h):
        with self._lock:
            if h in self._conns:
                self._conns.remove(h)
                _k32.CloseHandle(h)

    def _run(self):
        if WINDOWS:
            while not self._stop:
                h = _k32.CreateNamedPipeW(self.path, 3, 0, 255, 65536, 65536, 0, None)
                if h == wintypes.HANDLE(-1).value or not h:
                    time.sleep(0.02)
                    continue
                with self._lock:
                    self._conns.append(h)
                ok = _k32.ConnectNamedPipe(h, None)
                err = ctypes.get_last_error()
                if self._stop:
                    self._drop(h)
                    break
                if not ok and err != 535:  # ERROR_PIPE_CONNECTED
                    self._drop(h)
                    continue
                self.connections += 1
                t = threading.Thread(target=self._serve_pipe, args=(h,), daemon=True)
                t.start()
        else:
            while not self._stop:
                try:
                    c, _ = self._srv.accept()
                except socket.timeout:
                    continue
                except OSError:
                    break
                self.connections += 1
                threading.Thread(target=self._lines, args=(c,), daemon=True).start()

    def _serve_pipe(self, h):
        # Same conversation as _lines, over a synchronous pipe handle.
        def send(data):
            n = wintypes.DWORD(0)
            _k32.WriteFile(h, data, len(data), ctypes.byref(n), None)
        try:
            if not self.silent:
                if self.garbage:
                    send(b"{not json at all\n")
                else:
                    send((json.dumps({"kind": "hello", "version": self.hello_version}) + "\n").encode())
            buf = b""
            while not self._stop:
                tmp = ctypes.create_string_buffer(65536)
                got = wintypes.DWORD(0)
                if not _k32.ReadFile(h, tmp, 65536, ctypes.byref(got), None) or got.value == 0:
                    break
                buf += tmp.raw[:got.value]
                while b"\n" in buf:
                    line, buf = buf.split(b"\n", 1)
                    if not line:
                        continue
                    with self._lock:
                        self.requests.append(line.decode("utf-8", "replace"))
                    if self.silent:
                        continue
                    try:
                        req = json.loads(line)
                    except ValueError:
                        continue
                    with self._lock:
                        state = json.loads(json.dumps(self.state)) if self.state is not None else None
                    if state is None:
                        ans = {"kind": "response", "id": req.get("id", 0), "response": {"type": "error", "error": {"code": "not_joined", "detail": "x"}}}
                    else:
                        ans = {"kind": "response", "id": req.get("id", 0), "response": {"type": "state", **state}}
                    send((json.dumps(ans) + "\n").encode())
        except OSError:
            pass
        finally:
            _k32.DisconnectNamedPipe(h)
            self._drop(h)

    def close(self):
        self._stop = True
        if WINDOWS:
            with self._lock:
                handles = list(self._conns)
            for h in handles:
                try: _k32.CancelIoEx(h, None)
                except Exception: pass
                self._drop(h)
            # Unblock ConnectNamedPipe by connecting once.
            try:
                hh = _k32.CreateFileW(self.path, 0x00100183, 0, None, 3, 0, None)
                if hh not in (0, -1, None):
                    _k32.CloseHandle(hh)
            except Exception:
                pass
        else:
            try: self._srv.close()
            except OSError: pass
            try: os.unlink(self.path)
            except OSError: pass
        try: self._thread.join(timeout=2)
        except Exception: pass
