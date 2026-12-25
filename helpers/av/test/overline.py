"""A made-up network between helpers on this machine: everybody sees the others at addresses that are
its own, and what is sent there arrives late, thinned out or not at all, as told."""
import heapq, os, random, select, socket, threading, time

PORT = 47800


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
        self._socks = {}
        for i in range(self.n):
            for j in range(self.n):
                if i == j: continue
                s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
                for what in (socket.SO_RCVBUF, socket.SO_SNDBUF): s.setsockopt(socket.SOL_SOCKET, what, 4 << 20)
                s.bind((self.address(i, j), PORT))
                s.setblocking(False)
                self._socks[i, j] = s
        self._which = {s.fileno(): ij for ij, s in self._socks.items()}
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
        i, j = self._which[s.fileno()]
        for _ in range(64):
            try: p, who = s.recvfrom(4096)
            except (BlockingIOError, InterruptedError): return
            except OSError: return
            if who != (self.real[i], PORT): continue          # only who may see this address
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
            heapq.heappush(self._heap, (at + self.rtt / 2, self._count, i, j, p))

    def _go(self):
        socks = list(self._socks.values())
        while not self._stop:
            now = time.monotonic()
            while self._heap and self._heap[0][0] <= now:
                _, _, i, j, p = heapq.heappop(self._heap)
                try: self._socks[j, i].sendto(p, (self.real[j], PORT))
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
