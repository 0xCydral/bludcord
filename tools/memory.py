#!/usr/bin/env python3
"""Whether Krew grows while one scrolls for an hour, on Linux: memory.py KREW [ROUNDS] [--most MB]

Each round goes far up through two channels full of pictures and back, faster than anybody can, and then rests. After each it says how much
memory the program has to itself. A round is about ten minutes of somebody's reading. Fails when the last round has more than MB (12) over
the third: until then it fills what it keeps on purpose.
"""
import os, re, shutil, socket, subprocess, sys, tempfile, threading, time

here, app = os.path.dirname(os.path.abspath(__file__)), os.path.abspath(sys.argv[1])
rounds = int(sys.argv[2]) if len(sys.argv) > 2 and sys.argv[2].isdigit() else 6
most = float(sys.argv[sys.argv.index("--most") + 1]) if "--most" in sys.argv else 12
work = tempfile.mkdtemp(prefix="krew-memory-")
with socket.socket() as s:
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
server = subprocess.Popen([sys.executable, os.path.join(here, "fake_discord.py"), str(port), work + "/log"], env={**os.environ, "FAKE_LONG": "1500"}, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
play = ["wait 1200", "click 40 105", "wait 1500"]
def goto(name): return ["key ctrl+k", "wait 200", f"type {name}", "wait 200", "key enter", "wait 500"]


for n in range(rounds):
    for name in ("general", "pictures"):
        play += goto(name) + ["wheel 700 400 900", "wait 20"] * 220 + ["wheel 700 400 -2400", "wait 20"] * 110
    play += goto("general") + ["wait 2600", f"say round {n}"]
open(work + "/play", "w").write("\n".join(play) + "\nwait 1500\n")
env = {k: v for k, v in os.environ.items() if not k.startswith("KREW")}
env.update(XDG_CONFIG_HOME=work + "/config", XDG_CACHE_HOME=work + "/cache", KREW_TEST_SERVER=f"127.0.0.1:{port}", KREW_TOKEN="test-token", KREW_AV_TEST="1")
p = subprocess.Popen([app, "--play", work + "/play"], env=env, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)


def own():
    """Megabytes that nobody else has, those swapped out included."""
    t = open(f"/proc/{p.pid}/smaps_rollup").read()
    return sum(int(re.search(rf"^{k}:\s+(\d+)", t, re.M)[1]) for k in ("Private_Dirty", "Private_Clean", "Swap")) / 1024


got, began = [], time.monotonic()
for l in p.stdout:
    l = l.decode().strip()
    if l.startswith("round"):
        got.append(own())
        pages = sum("before=" in x for x in open(work + "/log"))
        print(f"{l}: {got[-1]:.0f} MB after {time.monotonic() - began:.0f} s, {pages} pages of older messages fetched", flush=True)
    elif l:
        print("      " + l, flush=True)
code = p.wait()
server.kill()
server.wait()
shutil.rmtree(work, ignore_errors=True)
grew = got[-1] - got[min(2, len(got) - 1)] if got else 0
bad = code != 0 or len(got) != rounds or grew > most
print(f"{'WRONG' if bad else 'ok   '} code {code}, {grew:+.0f} MB since the third round")
sys.exit(bad)
