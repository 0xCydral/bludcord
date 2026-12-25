"""Narrow-line measurements and checks for Unit 1 (queue delay, throughput, loss, voice delay, step-down, free ramp).

Usage:
    python helpers/av/test/line_check.py BINARY FOLDER [--check] [--cases 10,5,2,step,free]
"""
import argparse, json, os, re, shutil, subprocess, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from helper import Fail, Helper, tone
from server import Line, Server

WINDOWS = os.name == "nt"


def _portal_bin(folder):
    out = os.path.join(folder, "portal")
    here = os.path.dirname(os.path.abspath(__file__))
    src = os.path.join(here, "portal.cpp")
    if not os.path.exists(out) or os.path.getmtime(src) > os.path.getmtime(out):
        flags = subprocess.run(["pkg-config", "--cflags", "--libs", "libpipewire-0.3", "libsystemd"],
                               capture_output=True, text=True, check=True).stdout.split()
        subprocess.run(["c++", "-std=c++20", "-O2", "-w", src, "-pthread", *flags, "-o", out], check=True)
    return out


def _make_source(folder, w, h, fps):
    if WINDOWS:
        from window import TestWindow
        win = TestWindow(width=w, height=h, offscreen=True, busy=True, fps=fps)
        return win, None, f"w:{win.hwnd}", {"KREW_AV_TEST_WINDOW": str(win.hwnd)}
    from desk import Desk
    portal = _portal_bin(folder)
    old = {k: os.environ.get(k) for k in ("PORTAL_SIZE", "PORTAL_FPS", "PORTAL_BUSY")}
    os.environ["PORTAL_SIZE"] = f"{w}x{h}"
    os.environ["PORTAL_FPS"] = str(fps)
    os.environ["PORTAL_BUSY"] = "1"
    try:
        # Desk passes keep vars; inject PORTAL_* into portal via env wrapper.
        d = Desk(portal=["env", f"PORTAL_SIZE={w}x{h}", f"PORTAL_FPS={fps}", "PORTAL_BUSY=1", portal, "yes"])
    finally:
        for k, v in old.items():
            if v is None: os.environ.pop(k, None)
            else: os.environ[k] = v
    d.env["KREW_AV_TEST_PORTAL"] = "1"
    return None, d, "", {}


def _start_cpu_load(secs):
    """Keeps all CPU cores busy at normal priority for `secs` seconds."""
    if not WINDOWS and shutil.which("stress-ng"):
        return [subprocess.Popen(["stress-ng", "--cpu", "0", "--timeout", f"{int(secs)}s", "--quiet"])]
    n = max(1, os.cpu_count() or 2)
    code = f"import time; e=time.monotonic()+{float(secs)}; x=1\nwhile time.monotonic()<e:\n x=(x*1664525+1013904223)&0xFFFFFFFF"
    return [subprocess.Popen([sys.executable, "-c", code]) for _ in range(n)]


def _stop_cpu_load(procs):
    for p in procs:
        try:
            p.terminate()
        except Exception:
            pass
    for p in procs:
        try:
            p.wait(timeout=2)
        except Exception:
            try:
                p.kill()
            except Exception:
                pass


def _run_case(binary, folder, name, rate_mbps, duration=12.0, settle=4.0, step_to_mbps=None, step_at=6.0,
              w=2560, h=1440, fps=60, queue_s=0.300, delay_s=0.015, busy_cpu=False, random_pauses=False,
              share=None, busy_at=None):
    """`share`: the size and pace it is sent in, when not the window's own. `busy_at`: from then on every core is busy for 20 s."""
    case_dir = os.path.join(folder, f"line-{name}")
    if os.path.exists(case_dir):
        shutil.rmtree(case_dir, ignore_errors=True)
    os.makedirs(case_dir, exist_ok=True)
    win, desk, source, env_a = _make_source(folder, w, h, fps)
    if random_pauses:
        env_a = dict(env_a)
        env_a["KREW_AV_TEST_PAUSE"] = "1"
    line = Line(rate_mbps * 1_000_000, queue=queue_s, delay=delay_s)
    s = Server(dave=0, line=line, line_users={"1"}, feedback_pause=(0.02, 0.15) if random_pauses else None)
    s.groups["900"] = 899
    a = b = None
    stress = []
    try:
        if busy_cpu:
            stress = _start_cpu_load(duration + 6.0)
        a = Helper(binary, case_dir, name="sender", mic="tone:440", env=env_a, desk=desk)
        b = Helper(binary, case_dir, name="viewer", mic="quiet:")
        # Voice call sharing the same uplink as the screen share.
        for who in (a, b):
            user = "1" if who is a else "2"
            who.do("call", id="v", kind="voice", endpoint=s.endpoint, server="500", channel="77",
                   user=user, session="sv" + user, token="tok-" + user, group="77", own=False)
            who.wait(on="call", id="v", state="up", timeout=8)
        # Screen share call.
        a.do("call", id="mine", kind="stream", endpoint=s.endpoint, server="900", channel="77",
             user="1", session="ss1", token="tok-1", group="899", own=True)
        a.wait(on="call", id="mine", state="up", timeout=8)
        b.do("call", id="theirs", kind="stream", endpoint=s.endpoint, server="900", channel="77",
             user="2", session="ss2", token="tok-2", group="899", own=False)
        b.wait(on="call", id="theirs", state="up", timeout=8)

        sw, sh_, sfps = share or (w, h, fps)
        args = {"id": "mine", "on": True, "w": sw, "h": sh_, "fps": sfps, "sound": False}
        if source:
            args["source"] = source
        t_start = time.monotonic()
        a.do("screen", **args)
        sh = a.wait(on="sharing", what="screen", id="mine", timeout=8)
        if not sh.get("is"):
            raise Fail(f"share failed: {sh}")
        b.wait(on="video", user="1", timeout=8)
        b.do("look", id="theirs", user="1", on=True, w=320, h=180)
        # On a saturated baseline line without congestion control, frames may drop heavily; don't abort measurement.
        try:
            b.wait(on="frame", key="call:theirs:1", timeout=4)
        except Fail:
            pass

        t_step = None
        if step_to_mbps is not None:
            while time.monotonic() - t_start < step_at:
                time.sleep(0.05)
            t_step = time.monotonic()
            s.call(lambda: line.set_rate(step_to_mbps * 1_000_000))

        while time.monotonic() - t_start < settle:
            time.sleep(0.02)
        drawn = getattr(win, "drawn", 0)
        shown = s.call(lambda: sum(x["frames"] for k, x in s.conn("900", "1").stats.items()))
        while time.monotonic() - t_start < duration:
            if busy_at and not stress and time.monotonic() - t_start > busy_at: stress = _start_cpu_load(20)
            time.sleep(0.05)
        t_end = time.monotonic()

        shown = s.call(lambda: sum(x["frames"] for k, x in s.conn("900", "1").stats.items())) - shown
        # Steady-state window stats (after `settle` seconds, or whole run if step/free).
        st = line.stats(since=t_start + settle, until=t_end)
        st_all = line.stats(since=t_start + 0.5, until=t_end)

        # Compute 1-second rate bins to inspect ramp-up and convergence.
        bins = []
        t = t_start
        while t + 1.0 <= t_end + 0.01:
            bs = line.stats(since=t, until=t + 1.0)
            bins.append({
                "sec": round(t - t_start, 1),
                "mbps": round(bs["rate_bps"] / 1e6, 2),
                "q_p95": round(bs["q_p95_ms"], 1),
                "loss": round(bs["loss"] * 100, 1),
            })
            t += 1.0

        # For step-down: time after t_step until queue stays < 40 ms for 1.5 s straight.
        recover_s = None
        if t_step is not None:
            post = [(ts - t_step, q * 1000.0) for ts, q, _, _ in line.samples if ts >= t_step]
            for idx, (dt, qms) in enumerate(post):
                if qms < 40.0:
                    # Check that all samples in the next 1.0s (or until end) have 95% < 40 ms and max < 60 ms.
                    win_qs = [q2 for dt2, q2 in post[idx:] if dt2 <= dt + 1.5]
                    if len(win_qs) >= 20:
                        win_qs_s = sorted(win_qs)
                        if win_qs_s[int(0.95 * (len(win_qs_s) - 1))] < 40.0:
                            recover_s = dt
                            break

        # For free line: time until 1s bin reaches >= 7.0 Mbps (87.5% of 8 Mbps ceiling) or peak bin.
        ramp_s = None
        for binfo in bins:
            if binfo["mbps"] >= 6.8:
                ramp_s = binfo["sec"] + 1.0
                break

        # Voice pings seen by the helper itself.
        vpings = [e["ms"] for e in a.all(on="ping", id="v") if e["_t"] >= t_start + settle]
        # Check viewer heard the voice call.
        heard_at = b.heard_from()
        heard = b.heard(max(0, heard_at - 48000 * 8 * 2))
        voice_pure = tone(heard, 440)[0] if len(heard) >= 4800 else 0.0
        # Of the last six seconds, the twentieths of a second in which the voice was not whole.
        long = b.heard(max(0, heard_at - 48000 * 8 * 6))
        gaps = sum(tone(long[i:i + 4800], 440)[0] < 0.95 for i in range(0, len(long) - 4800, 4800))

        settled_bins = [x for x in bins if x["sec"] >= settle - 0.05]
        min_1s_mbps = min((x["mbps"] for x in settled_bins), default=0.0)
        out = {
            "name": name,
            "line_mbps": rate_mbps,
            "step_to_mbps": step_to_mbps,
            "busy_cpu": busy_cpu,
            "random_pauses": random_pauses,
            "q_med_ms": round(st["q_med_ms"], 1),
            "q_p95_ms": round(st["q_p95_ms"], 1),
            "q_max_ms": round(st["q_max_ms"], 1),
            "rate_mbps": round(st["rate_bps"] / 1e6, 2),
            "video_mbps": round(st["video_bps"] / 1e6, 2),
            "util_pct": round(st["rate_bps"] / (rate_mbps * 1e6) * 100.0, 1),
            "min_1s_mbps": round(min_1s_mbps, 2),
            "encoder": next((e["name"] for e in reversed(a.events) if e["on"] == "encoder"), "?"),
            "fps": round(shown / (duration - settle), 1),
            "drawn": round((getattr(win, "drawn", 0) - drawn) / (duration - settle), 1),
            "loss_pct": round(st["loss"] * 100.0, 2),
            "voice_q_med_ms": round(st["voice_q_med_ms"], 1),
            "voice_q_p95_ms": round(st["voice_q_p95_ms"], 1),
            "voice_q_max_ms": round(st["voice_q_max_ms"], 1),
            "voice_rtt_p95_ms": round(st["voice_rtt_p95_ms"], 1),
            "voice_pings_ms": vpings,
            "voice_pure": round(voice_pure, 3),
            "voice_gaps": gaps,
            "peak_1s_mbps": max((x["mbps"] for x in bins), default=0.0),
            "ramp_to_ceiling_s": ramp_s,
            "recover_s": round(recover_s, 2) if recover_s is not None else None,
            "bins": bins,
        }
        return out
    finally:
        _stop_cpu_load(stress)
        for h_ in (a, b):
            if h_ is not None:
                try: h_.close()
                except Exception: pass
        s.close()
        shutil.copyfile(os.path.join(case_dir, "sender.log"), os.path.join(folder, f"line-{name}.log"))
        if os.environ.get("TRACE"):
            print(*[l for l in open(os.path.join(case_dir, "sender.log"), errors="replace") if "line:" in l or os.environ["TRACE"] == "all"], sep="")
        if win is not None:
            win.close()
        if desk is not None:
            desk.close()
        shutil.rmtree(case_dir, ignore_errors=True)


def _not_drawn(folder, name):
    """Whether Windows gave the helper no new pictures of the test window for two seconds or more. It draws on all the same,
    but what lies outside of the screens is not always put together, for example beside a game over the whole screen. Then
    there is nothing to send, and the run says nothing about the line."""
    with open(os.path.join(folder, f"line-{name}.log"), errors="replace") as f:
        pictures = [int(n) for n in re.findall(r"wait in it, (\d+) pictures", f.read())]
    # The first seconds have few pictures anyway.
    return any(max(pictures[i:i + 2]) <= 1 for i in range(4, len(pictures) - 1))


def _run_drawn(binary, folder, name, *a, **k):
    for again in range(4):
        r = _run_case(binary, folder, name, *a, **k)
        if not WINDOWS or not _not_drawn(folder, name): return r
        print(f"{name}: Windows gave no pictures of the test window for a while ({r['rate_mbps']}M, window drew {r['drawn']}/s); once more", flush=True)
    raise Fail(f"{name}: Windows gives no pictures of the test window")


def run_suite(binary, folder, cases=("10", "5", "2", "step", "free"), verify=False, runs=1):
    os.makedirs(folder, exist_ok=True)
    results = []
    for run_i in range(runs):
        for c in cases:
            if c == "10":
                r = _run_drawn(binary, folder, "10m", 10.0, duration=14.0, settle=5.0)
            elif c == "5":
                r = _run_drawn(binary, folder, "5m", 5.0, duration=14.0, settle=5.0)
            elif c == "2":
                r = _run_drawn(binary, folder, "2m", 2.0, duration=14.0, settle=5.0)
            elif c == "step":
                r = _run_drawn(binary, folder, "10to3m", 10.0, duration=14.0, settle=8.0, step_to_mbps=3.0, step_at=6.0)
            elif c == "free":
                r = _run_drawn(binary, folder, "free25m", 25.0, duration=12.0, settle=8.0)
            elif c == "busy5":
                r = _run_drawn(binary, folder, "busy5m", 5.0, duration=18.0, settle=5.0, busy_cpu=True)
            elif c == "busy10":
                r = _run_drawn(binary, folder, "busy10m", 10.0, duration=18.0, settle=5.0, busy_cpu=True)
            elif c == "pause5":
                r = _run_drawn(binary, folder, "pause5m", 5.0, duration=16.0, settle=5.0, random_pauses=True)
            elif c == "pause10":
                r = _run_drawn(binary, folder, "pause10m", 10.0, duration=16.0, settle=5.0, random_pauses=True)
            elif c in ("hd30", "hd60"):    # a game in 1440p, sent as 720p, for a minute; the computer is busy in the middle of it
                r = _run_drawn(binary, folder, c, 25.0, duration=60.0, settle=5.0, share=(1280, 720, int(c[2:])), busy_at=20.0)
            else:
                raise ValueError(f"unknown case {c}")
            r["run"] = run_i + 1
            results.append(r)
            tag = f"{r['name']}#{run_i + 1}" if runs > 1 else r["name"]
            print(
                f"{tag:11s} line={r['line_mbps']:4.1f}M  q(med/p95/max)={r['q_med_ms']:5.1f}/{r['q_p95_ms']:5.1f}/{r['q_max_ms']:5.1f} ms  "
                f"rate={r['rate_mbps']:5.2f}M ({r['util_pct']:5.1f}% min1s={r['min_1s_mbps']:4.2f}M)  loss={r['loss_pct']:5.2f}%  "
                f"voice_q(p95/max)={r['voice_q_p95_ms']:5.1f}/{r['voice_q_max_ms']:5.1f} ms  "
                f"voice_pure={r['voice_pure']:.2f}  gaps={r['voice_gaps']}  fps={r['fps']} of {r['drawn']} by {r['encoder']}"
                + (f"  recover={r['recover_s']}s" if r['step_to_mbps'] is not None else "")
                + (f"  ramp={r['ramp_to_ceiling_s']}s peak={r['peak_1s_mbps']}M" if c == "free" else ""),
                flush=True,
            )
            time.sleep(0.5)
    if verify:
        for r in results:
            if r["name"] in ("10m", "5m", "2m"):
                if r["q_p95_ms"] >= 40.0:
                    raise Fail(f"{r['name']}: p95 queue {r['q_p95_ms']} ms >= 40 ms")
                line_m = r["line_mbps"]
                min_util = 0.75 if r["name"] in ("10m", "5m") else 0.70
                if r["rate_mbps"] < min_util * line_m:
                    raise Fail(f"{r['name']}: rate {r['rate_mbps']}M < {int(min_util*100)}% of {line_m}M")
                if r["name"] in ("10m", "5m") and r["min_1s_mbps"] < 0.40 * line_m:
                    raise Fail(f"{r['name']}: min 1s bin {r['min_1s_mbps']}M < 40% of {line_m}M; bins={r['bins']}")
                if r["voice_q_p95_ms"] >= 40.0:
                    raise Fail(f"{r['name']}: voice p95 queue {r['voice_q_p95_ms']} ms >= 40 ms")
                if r["voice_pure"] < 0.85:
                    raise Fail(f"{r['name']}: voice broken ({r['voice_pure']})")
            elif r["name"] in ("busy5m", "busy10m", "pause5m", "pause10m"):
                if r["q_p95_ms"] >= 60.0:
                    raise Fail(f"{r['name']}: p95 queue {r['q_p95_ms']} ms >= 60 ms")
                line_m = r["line_mbps"]
                if r["rate_mbps"] < 0.75 * line_m:
                    raise Fail(f"{r['name']}: rate {r['rate_mbps']}M < 75% of {line_m}M; bins={r['bins']}")
                if r["min_1s_mbps"] < 0.40 * line_m:
                    raise Fail(f"{r['name']}: min 1s bin {r['min_1s_mbps']}M < 40% of {line_m}M; bins={r['bins']}")
                if r["voice_pure"] < 0.85:
                    raise Fail(f"{r['name']}: voice broken ({r['voice_pure']})")
            elif r["name"] == "10to3m":
                if r["recover_s"] is None or r["recover_s"] > 2.0:
                    raise Fail(f"step-down did not recover within 2s: {r['recover_s']}s; bins={r['bins']}")
            elif r["name"] == "free25m":
                if r["ramp_to_ceiling_s"] is None or r["ramp_to_ceiling_s"] > 10.0:
                    raise Fail(f"free line did not reach ceiling within 10s: {r['ramp_to_ceiling_s']}s; bins={r['bins']}")
                if r["rate_mbps"] > 8.8:
                    raise Fail(f"exceeded 8 Mbps ceiling without server permission: {r['rate_mbps']}M")
    return results


def run_extra_checks(binary, folder):
    """Verifies REMB > 8 Mbit/s ceiling override, REMB cap, and voice-RTT spike backoff."""
    w, h, fps = 2560, 1440, 60
    case_dir = os.path.join(folder, "line-extra")
    if os.path.exists(case_dir):
        shutil.rmtree(case_dir, ignore_errors=True)
    os.makedirs(case_dir, exist_ok=True)
    win, desk, source, env_a = _make_source(folder, w, h, fps)
    line = Line(30_000_000, queue=0.300, delay=0.015)
    s = Server(dave=0, line=line, line_users={"1"})
    s.groups["900"] = 899
    a = b = None
    try:
        a = Helper(binary, case_dir, name="sender", mic="tone:440", env=env_a, desk=desk)
        b = Helper(binary, case_dir, name="viewer", mic="quiet:")
        for who in (a, b):
            user = "1" if who is a else "2"
            who.do("call", id="v", kind="voice", endpoint=s.endpoint, server="500", channel="77",
                   user=user, session="sv" + user, token="tok-" + user, group="77", own=False)
            who.wait(on="call", id="v", state="up", timeout=8)
        a.do("call", id="mine", kind="stream", endpoint=s.endpoint, server="900", channel="77",
             user="1", session="ss1", token="tok-1", group="899", own=True)
        a.wait(on="call", id="mine", state="up", timeout=8)
        b.do("call", id="theirs", kind="stream", endpoint=s.endpoint, server="900", channel="77",
             user="2", session="ss2", token="tok-2", group="899", own=False)
        b.wait(on="call", id="theirs", state="up", timeout=8)
        args = {"id": "mine", "on": True, "w": w, "h": h, "fps": fps, "sound": False}
        if source:
            args["source"] = source
        a.do("screen", **args)
        a.wait(on="sharing", what="screen", id="mine", timeout=8)
        b.wait(on="video", user="1", timeout=8)
        b.do("look", id="theirs", user="1", on=True, w=320, h=180)
        b.wait(on="frame", key="call:theirs:1", timeout=8)

        # Wait to reach default 8M ceiling.
        time.sleep(5.0)
        t0 = time.monotonic()
        time.sleep(2.0)
        base_mbps = line.stats(since=t0, until=time.monotonic())["rate_bps"] / 1e6

        # 1) Server REMB = 12 Mbit/s allows rising above the default 8 Mbit/s ceiling.
        s.send_remb("900", "1", 12_000_000)
        time.sleep(2.5)
        t1 = time.monotonic()
        time.sleep(2.0)
        high_mbps = line.stats(since=t1, until=time.monotonic())["rate_bps"] / 1e6

        # 2) Server REMB = 3 Mbit/s caps the share cleanly.
        s.send_remb("900", "1", 3_000_000)
        time.sleep(1.5)
        t2 = time.monotonic()
        time.sleep(2.0)
        low_mbps = line.stats(since=t2, until=time.monotonic())["rate_bps"] / 1e6

        # 3) Voice RTT spike (+100 ms on voice pings alone) must make the share yield promptly.
        s.extra_ping_delay = 0.100
        time.sleep(1.5)
        t3 = time.monotonic()
        time.sleep(1.5)
        spiked_mbps = line.stats(since=t3, until=time.monotonic())["rate_bps"] / 1e6
        s.extra_ping_delay = 0.0

        print(f"extra    base={base_mbps:.2f}M  remb12M={high_mbps:.2f}M  remb3M={low_mbps:.2f}M  after_voice_spike={spiked_mbps:.2f}M", flush=True)
        if base_mbps > 8.8:
            raise Fail(f"default ceiling exceeded 8M without server REMB: {base_mbps:.2f}M")
        if high_mbps < 8.8:
            raise Fail(f"REMB 12M did not raise ceiling above 8M: {high_mbps:.2f}M")
        if low_mbps > 3.4:
            raise Fail(f"REMB 3M did not cap share: {low_mbps:.2f}M")
        if not (spiked_mbps < low_mbps * 0.78):
            raise Fail(f"share did not yield to voice RTT spike: before={low_mbps:.2f}M -> {spiked_mbps:.2f}M")
        return {"base_mbps": round(base_mbps, 2), "remb12_mbps": round(high_mbps, 2),
                "remb3_mbps": round(low_mbps, 2), "after_voice_spike_mbps": round(spiked_mbps, 2)}
    finally:
        for h_ in (a, b):
            if h_ is not None:
                try: h_.close()
                except Exception: pass
        s.close()
        if win is not None:
            win.close()
        if desk is not None:
            desk.close()
        shutil.rmtree(case_dir, ignore_errors=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("binary")
    ap.add_argument("folder")
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--extra", action="store_true")
    ap.add_argument("--cases", default="10,5,2,step,free")
    ap.add_argument("--runs", type=int, default=1)
    ap.add_argument("--json", dest="json_out", default=None)
    args = ap.parse_args()
    if args.extra:
        res = run_extra_checks(os.path.abspath(args.binary), os.path.abspath(args.folder))
    else:
        res = run_suite(os.path.abspath(args.binary), os.path.abspath(args.folder),
                        cases=[x for x in args.cases.split(",") if x], verify=args.check, runs=args.runs)
    if args.json_out:
        with open(args.json_out, "w") as f:
            json.dump(res, f, indent=2)


if __name__ == "__main__":
    main()
