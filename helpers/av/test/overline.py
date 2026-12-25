"""A made-up network between helpers on this machine: everybody sees the others at addresses that are
its own, and what is sent there arrives late, thinned out or not at all, as told."""
import heapq, os, random, select, socket, threading, time

PORTS = [49800 + 1024 * k for k in range(16)]          # as direct.hpp has them


def deaf_to_resets(s):
    """On Windows a packet to a port nobody has makes the next call on that socket fail, and what it was for is lost."""
    if os.name != "nt": return
    import ctypes
    from ctypes import wintypes
    ws = ctypes.WinDLL("ws2_32", use_last_error=True)
    off, done = wintypes.DWORD(0), wintypes.DWORD(0)
    if ws.WSAIoctl(ctypes.c_size_t(s.fileno()), wintypes.DWORD(0x9800000C), ctypes.byref(off), 4, None, 0, ctypes.byref(done), None, None):
        raise OSError("SIO_UDP_CONNRESET: %d" % ctypes.get_last_error())


class Net:
    """`real` are the helpers' own addresses. address(i, j) is where i finds j."""
    def __init__(self, real, base):
        self.real, self.n = real, len(real)
        self.base = base                                      # "127.x.y."
        self.rate = [0.0] * self.n                            # bits a second out of each, 0: no limit
        self.thin = {}                                        # (i, j): bits a second of that way alone
        self.queue = 0.3                                      # seconds
        self.rtt = 0.0
        self.loss, self.bursts = 0.0, False
        self.dead = set()                                     # pairs (i, j) nothing goes between
        self.sent = [0] * self.n                              # bytes that left, with their heads
        self.biggest = 0
        self.random = random.Random(7)
        self._busy, self._run = [0.0] * self.n, 0
        self._heap, self._count = [], 0
        self._way, self.went = {}, {}                         # and what went each way, in bytes
        self._stop = False
        self._winmm = None
        if os.name == "nt":
            import ctypes
            self._winmm = ctypes.WinDLL("winmm")          # else nothing is ever on time to a millisecond
            self._winmm.timeBeginPeriod(1)
        self._socks, self._port = {}, [0] * self.n             # and the one that each helper has, once it is known
        for i in range(self.n):
            for j in range(self.n):
                if i == j: continue
                for port in PORTS:
                    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
                    for what in (socket.SO_RCVBUF, socket.SO_SNDBUF): s.setsockopt(socket.SOL_SOCKET, what, 4 << 20)
                    s.bind((self.address(i, j), port))
                    s.setblocking(False)
                    deaf_to_resets(s)
                    self._socks[i, j, port] = s
        self._which = {s.fileno(): ijp for ijp, s in self._socks.items()}
        self._thread = threading.Thread(target=self._go, daemon=True)
        self._thread.start()

    def address(self, i, j):
        return self.base + str(100 + i * 12 + j)

    def cut(self, on, i=0, j=1):
        for ij in ((i, j), (j, i)): (self.dead.add if on else self.dead.discard)(ij)

    def _lost(self):
        if not self.loss: return False
        if self._run:
            self._run -= 1
            return True
        if self.bursts:
            if self.random.random() < self.loss / 8:
                self._run = 7
                return True
            return False
        return self.random.random() < self.loss

    def _take(self, s):
        i, j, port = self._which[s.fileno()]
        for _ in range(64):
            try: p, who = s.recvfrom(4096)
            except (BlockingIOError, InterruptedError): return
            except OSError: return
            if who[0] != self.real[i] or who[1] not in PORTS: continue          # only who may see this address
            if self._port[i] != who[1]: self._port[i], self._found = who[1], True
            if self._port[j] not in (0, port): continue       # nobody there
            now, wire = time.monotonic(), len(p) + 28
            self.biggest = max(self.biggest, wire)
            at = now
            if self.rate[i]:
                busy = max(self._busy[i], now)
                if busy - now > self.queue: continue
                at = self._busy[i] = busy + wire * 8 / self.rate[i]
            self.sent[i] += wire
            if (i, j) in self.thin:
                busy = max(self._way.get((i, j), 0.0), at)
                if busy - at > self.queue: continue
                at = self._way[i, j] = busy + wire * 8 / self.thin[i, j]
            self.went[i, j] = self.went.get((i, j), 0) + wire
            if (i, j) in self.dead or self._lost(): continue
            self._count += 1
            heapq.heappush(self._heap, (at + self.rtt / 2, self._count, i, j, who[1], port, p))

    def _go(self):
        self._found, socks = True, []
        while not self._stop:
            if self._found:
                # Whose port is known is listened for at that one alone, which spares most of the work.
                self._found = False
                socks = [s for (i, j, port), s in self._socks.items() if self._port[j] in (0, port)]
            now = time.monotonic()
            while self._heap and self._heap[0][0] <= now:
                _, _, i, j, by, port, p = heapq.heappop(self._heap)
                try: self._socks[j, i, by].sendto(p, (self.real[j], port))
                except OSError: pass
            wait = 0.01 if not self._heap else min(0.01, max(0.0, self._heap[0][0] - time.monotonic()))
            try: ready = select.select(socks, [], [], wait)[0]
            except (OSError, ValueError): return
            for s in ready: self._take(s)

    def close(self):
        self._stop = True
        self._thread.join(2)
        for s in self._socks.values(): s.close()
        if self._winmm: self._winmm.timeEndPeriod(1)
