#!/usr/bin/env python3
"""moved.py KREW : what was kept under the name before (bludcord) is there at Krew's first start, and is not taken twice.

Runs beside the clock against the made-up Discord, in folders of its own; the credential store is not touched (a test server
keeps Krew from it).
"""
import json, os, shutil, socket, subprocess, sys, tempfile, time

here = os.path.dirname(os.path.abspath(__file__))
app = os.path.abspath(sys.argv[1])
work = tempfile.mkdtemp(prefix="krew-test-")
wrong = 0


def check(what, good, more=""):
    global wrong
    wrong += not good
    print(("ok    " if good else "WRONG ") + what + ("" if good else f"   {more}"), flush=True)


def until(what, seconds):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        if what():
            return True
        time.sleep(0.05)
    return False


def read(path):
    try:
        with open(path, encoding="utf-8") as f:
            return f.read()
    except OSError:
        return None


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8") as f:
        f.write(text)


config, cache, log = (os.path.join(work, n) for n in ("config", "cache", "log"))
old, new = os.path.join(config, "bludcord"), os.path.join(config, "krew")
write(os.path.join(old, "prefs.json"), json.dumps({"notify": False, "size": 110, "ears": {"in_gain": 90, "hushed": ["7"], "loud": {"7": 40}}}))
write(os.path.join(old, "token"), "test-token")
write(os.path.join(cache, "bludcord", "past.json"), '{"from":"before"}')
with socket.socket() as s:
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
server = subprocess.Popen([sys.executable, os.path.join(here, "fake_discord.py"), str(port), log], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
env = {k: v for k, v in os.environ.items() if not k.upper().startswith("KREW")}
env.update(APPDATA=config, LOCALAPPDATA=cache, XDG_CONFIG_HOME=config, XDG_CACHE_HOME=cache, KREW_TEST_SERVER=f"127.0.0.1:{port}", KREW_AV_TEST="1",
           KREW_TEST_TRAY=f"moved-{os.getpid()}", KREW_TEST_RUN=f"moved-{os.getpid()}")


def run(until_true, seconds=15):
    p = subprocess.Popen([app, "--hidden"], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        return until(until_true, seconds)
    finally:
        time.sleep(0.5)
        p.kill()
        p.wait()


def signed_in():
    return '"op": 2' in (read(log) or "") or '"gateway": 2' in (read(log) or "")


try:
    until(lambda: read(log) is not None, 5)
    time.sleep(0.5)
    check("signs in with what the name before kept", run(signed_in), (read(log) or "")[-400:])
    kept = json.loads(read(os.path.join(new, "prefs.json")) or "{}")
    check("the settings came along", kept.get("size") == 110 and kept.get("notify") is False and kept.get("ears", {}).get("hushed") == ["7"], kept)
    check("the last messages were fetched too", read(os.path.join(cache, "krew", "past.json")) is not None)
    check("the old folder is as it was", read(os.path.join(old, "token")) == "test-token" and json.loads(read(os.path.join(old, "prefs.json")))["size"] == 110)
    # What is changed there afterwards is not taken over any more.
    write(os.path.join(old, "prefs.json"), json.dumps({"size": 175}))
    before = len(read(log) or "")
    run(lambda: len(read(log) or "") > before + 200)
    check("it happens once", json.loads(read(os.path.join(new, "prefs.json")) or "{}").get("size") == 110)
finally:
    server.kill()
    server.wait()
    for _ in range(40):
        shutil.rmtree(work, ignore_errors=True)
        if not os.path.exists(work):
            break
        time.sleep(0.2)
print("all well" if not wrong else f"{wrong} wrong")
sys.exit(bool(wrong))
