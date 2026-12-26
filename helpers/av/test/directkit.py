"""Sets up helpers, made-up Overlan services and calls for the direct-stream checks."""
import os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from helper import Fail, Helper
from overlan import OverlanFake, make_state
from server import Server
from overline import Net


def loopback(n, group=1):
    """n addresses on this machine's loopback range, different for each test process."""
    oct2 = 20 + (os.getpid() % 200)
    return ["127.%d.%d.%d" % (oct2, group, i) for i in range(1, n + 1)]


class Party:
    """One helper with its own made-up Overlan service."""
    def __init__(self, binary, folder, name, address, node_id, overlan_name, members, env=None, mic="quiet:", desk=None):
        self.address, self.node_id, self.overlan_name, self.name = address, node_id, overlan_name, name
        self.members = members          # list of dicts: id, name, address, online, path, rtt, loss, jitter
        self.fake = OverlanFake(folder, state=make_state((node_id, overlan_name, address), members))
        e = dict(env or {})
        e["KREW_AV_TEST_OVERLAN"] = self.fake.path
        e["KREW_AV_TEST_OVERLAN_EVERY_MS"] = os.environ.get("KREW_AV_TEST_OVERLAN_EVERY_MS", "100")
        self.h = Helper(binary, folder, name=name, env=e, mic=mic, desk=desk)

    def set_members(self, members):
        self.members = members
        self.fake.set_members(members)

    def close(self):
        try: self.h.close()
        except Exception: pass
        try: self.fake.close()
        except Exception: pass


def members_of(parties, exclude_id, **changes):
    out = []
    for p in parties:
        if p.node_id == exclude_id:
            continue
        m = {"id": p.node_id, "name": p.overlan_name, "address": p.address, "online": True, "path": "direct", "rtt": 40, "loss": 0, "jitter": 1}
        m.update(changes.get(p.node_id, {}))
        out.append(m)
    return out


class StreamRoom:
    """A made-up Discord with a stream call; `party` with own=True shares, the others watch."""
    def __init__(self, binary, folder, count=2, group=1, dave=1, names=None, overlan_names=None, server_id="900", channel="77",
                 users=None, join_voice=False, env=None, direct_known=None, mic="quiet:", line=False, desk=None):
        self.folder = folder
        self.addresses = loopback(count, group)
        names = names or ["p%d" % i for i in range(count)]
        overlan_names = overlan_names or ["Friend%d" % (i + 1) for i in range(count)]
        users = users or [str(i + 1) for i in range(count)]
        self.users = users
        self.s = Server(dave=dave)
        self.s.groups[server_id] = int(server_id) - 1
        self.parties = []
        self.net = self.window = None
        if os.name == "nt" and line:
            # A window of our own, off the screen, stands for the screen that is shared.
            from window import TestWindow
            w, h = (int(x) for x in os.environ.get("DIRECT_WINDOW", "1280x720").split("x"))
            self.window = TestWindow(width=w, height=h, offscreen=True, busy=True, fps=60)
        if line:
            # Everybody knows everybody, and a made-up network lies between them.
            self.net = Net(self.addresses, self.addresses[0].rsplit(".", 1)[0] + ".")
            direct_known = {i: [{"member": j + 1, "user": users[j], "ok": True} for j in range(count) if j != i] for i in range(count)}
        # Every snapshot lists everyone else first; helpers start after the fakes.
        for i in range(count):
            members = [{"id": j + 1, "name": overlan_names[j], "address": self.net.address(i, j) if line else self.addresses[j], "online": True, "path": "direct", "rtt": 40,
                        "loss": 0, "jitter": 1} for j in range(count) if j != i]
            shown = {"KREW_AV_TEST_WINDOW": str(self.window.hwnd)} if self.window and i == 0 else {}
            p = Party(binary, folder, names[i], self.addresses[i], i + 1, overlan_names[i], members, env={**(env or {}), **shown}, mic=mic, desk=desk if i == 0 else None)
            self.parties.append(p)
        self.server_id, self.channel = server_id, channel
        if join_voice:
            for i, p in enumerate(self.parties):
                p.h.do("call", id="v", kind="voice", endpoint=self.s.endpoint, server="500", channel=channel, user=users[i],
                       session="sv" + users[i], token="tok-" + users[i], group=channel, own=False)
            for p in self.parties:
                p.h.wait(on="call", id="v", state="up", timeout=8)
        for i, p in enumerate(self.parties):
            own = i == 0
            cid = "mine" if own else "theirs"
            extra = {}
            if direct_known and i in direct_known:
                extra["direct_known"] = direct_known[i]
            p.call_id = cid
            p.h.do("call", id=cid, kind="stream", endpoint=self.s.endpoint, server=server_id, channel=channel, user=users[i],
                   session="ss" + users[i], token="tok-" + users[i], group=str(int(server_id) - 1), own=own, **extra)
        for p in self.parties:
            p.h.wait(on="call", id=p.call_id, state="up", timeout=8)

    def wait_direct(self, party, timeout=8, **want):
        """Waits for a `direct` status line of this party that has `want` fields (peers checked by `peer_ok`)."""
        return party.h.wait(on="direct", id=party.call_id, timeout=timeout, **want)

    def wait_peer(self, party, user, ok=True, timeout=8):
        end = time.monotonic() + timeout
        while True:
            e = party.h.wait(on="direct", id=party.call_id, timeout=max(0.1, end - time.monotonic()),
                             peers=lambda ps: any(p.get("user") == user and bool(p.get("ok")) == ok for p in ps))
            return e

    def answer(self, party, member, user, ok=True):
        party.h.do("direct_who", id=party.call_id, member=member, user=user, ok=ok)

    def share(self, **how):
        """The first one shares its (made-up) screen, the others look at it."""
        me = self.parties[0]
        me.h.do("screen", id="mine", on=True, source="w:%d" % self.window.hwnd if self.window else "", **{"w": 640, "h": 360, "fps": 30, "sound": False, **how})
        me.h.wait(on="sharing", id="mine", timeout=8, **{"is": True})
        for p in self.parties[1:]:
            p.h.wait(on="video", user=self.users[0], timeout=8)
            p.h.do("look", id="theirs", user=self.users[0], on=True, w=320, h=320)

    def wait_way(self, party, way, timeout=12, since=None):
        """Until this one's pictures come this way; the watch as it was told."""
        def there(ws): return any(w["way"] == way for w in ws)
        return party.h.wait(on="direct", id=party.call_id, timeout=timeout, since=since, watches=there)["watches"][0]

    def viewers(self):
        """The newest word of the one who shares on who watches directly, by user."""
        es = self.parties[0].h.all(since=0, on="direct", id="mine")
        return {v["user"]: v for v in es[-1]["viewers"]} if es else {}

    def watch(self, party):
        """The newest word on what this one watches."""
        es = [e for e in party.h.all(since=0, on="direct", id=party.call_id) if e["watches"]]
        return es[-1]["watches"][0] if es else None

    def by_discord(self):
        """Packets of pictures the made-up Discord got from the one who shares."""
        c = self.s.conn(self.server_id, self.users[0])
        return c.stats.get(c.ssrc + 1, {"got": 0})["got"]

    def close(self):
        for p in self.parties:
            p.close()
        if self.net: self.net.close()
        if self.window: self.window.close()
        try: self.s.close()
        except Exception: pass
