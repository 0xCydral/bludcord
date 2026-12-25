"""Measures the direct stream between real helpers over a made-up network, a few cases at a time:
    direct_check.py BINARY FOLDER [MBIT,RTT,LOSS ...]
The pictures are filled up to the encoder's rate, so that a small one loads the line as 1440p would.
On Windows DIRECT_WINDOW=2560x1440 shares a window of that size as it is, nothing filled, and says which encoder did it."""
import json, os, subprocess, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

CASES = ["10,40,0", "10,80,6", "10,130,6", "20,40,6", "20,80,2", "20,130,0", "20,130,6", "40,80,0", "40,130,6"]
SETTLE, MEASURE = 9, 9


def one(binary, folder, case):
    from directkit import StreamRoom
    mbit, rtt, loss = (float(x) for x in case.split(","))
    os.makedirs(folder, exist_ok=True)
    began = time.monotonic()
    r = StreamRoom(binary, folder, group=1, line=True, env={} if "DIRECT_WINDOW" in os.environ else {"KREW_AV_TEST_DIRECT_FILL": "1"})
    try:
        b = r.parties[1]
        r.net.rate[0], r.net.rtt, r.net.loss = mbit * 1e6, rtt / 1000, loss / 100
        r.share()
        t = time.monotonic()
        first = r.wait_way(b, "direct", timeout=20)
        first_at = time.monotonic() - t
        time.sleep(max(0, SETTLE - first_at))
        i, t, was, sent = len(b.h.events), time.monotonic(), r.watch(b), r.net.sent[0]
        time.sleep(MEASURE)
        span = time.monotonic() - t
        at = [e["_t"] for e in b.h.all(since=i, on="frame", key="call:theirs:1")]
        steps = [y - x for x, y in zip(at, at[1:])]
        w, sent = r.watch(b), r.net.sent[0] - sent
        cpu = r.parties[0].h.cpu()
        time.sleep(2)
        cpu = (r.parties[0].h.cpu() - cpu) / 2
        used = [l.split("] ")[-1].strip() for l in open(os.path.join(folder, "p0.log"), errors="replace") if "encoding " in l or "failed" in l]
        print(json.dumps({"encoders": used, "cores": cpu, "case": case, "shown": len(at) / span, "whole": (w["pictures"] - was["pictures"]) / span,
                          "over100": sum(s > 0.1 for s in steps), "longest": max(steps, default=99) * 1000,
                          "mbit": sent * 8 / span / 1e6, "delay": w["delay"], "held": w["held"],
                          "direct_after": first_at, "way": w["way"], "size": "%dx%d %d" % (w["w"], w["h"], w["fps"])}))
    finally:
        r.close()


def main():
    binary, folder = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    if sys.argv[3:4] == ["--one"]: return one(binary, os.path.join(folder, sys.argv[4]), sys.argv[4])
    waiting, running = list(sys.argv[3:] or CASES), []
    print("| line Mbit/s | round trip ms | loss | shown a second | whole a second | gaps over 100 ms | longest ms | sent Mbit/s | delay ms | held ms | direct after s |")
    print("|---|---|---|---|---|---|---|---|---|---|---|", flush=True)
    bad = 0
    while waiting or running:
        while waiting and len(running) < int(os.environ.get("JOBS", 3)):
            c = waiting.pop(0)
            running.append((c, subprocess.Popen([sys.executable, os.path.abspath(__file__), binary, folder, "--one", c], stdout=subprocess.PIPE,
                                                stderr=subprocess.STDOUT, text=True)))
        c, p = running.pop(0)
        out = p.communicate(timeout=90)[0]
        try: x = json.loads(out.strip().splitlines()[-1])
        except (ValueError, IndexError):
            bad += 1
            print("%s failed: %s" % (c, out[-1200:]), flush=True)
            continue
        m, rtt, loss = c.split(",")
        bad += x["way"] != "direct"
        print("| %s | %s | %s %% | %.1f | %.1f | %d | %.0f | %.1f | %d | %d | %.1f |%s" % (m, rtt, loss, x["shown"], x["whole"], x["over100"], x["longest"], x["mbit"],
              x["delay"], x["held"], x["direct_after"], "" if x["way"] == "direct" else " NOT DIRECT"), flush=True)
        if "DIRECT_WINDOW" in os.environ: print("  %s; %.2f cores for all encoding; %s" % (x["size"], x["cores"], "; ".join(x["encoders"])), flush=True)
    sys.exit(bad != 0)


if __name__ == "__main__":
    main()
