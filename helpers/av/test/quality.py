#!/usr/bin/env python3
"""How good the pictures are that someone who watches gets: quality.py PICTURE FFMPEG [what...]

PICTURE is test/picture.cpp, built. FFMPEG has libvmaf. Each line of `what` is SCENE:WxH:OUTxOUT:FPS:KBIT[:clear].
A picture is judged as large as it was before it was scaled down, as someone sees it who gives the stream the whole screen.
Prints VMAF (mean and the worst twentieth) and SSIM, and what the encoder said.
"""
import json, os, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

SECONDS = float(os.environ.get("SECONDS", 3))


def judge(picture, ffmpeg, what, up="lanczos"):
    scene, size, out, fps, kbit, *more = what.split(":")
    w, h = size.split("x"); ow, oh = out.split("x"); n = str(int(int(fps) * SECONDS))
    with tempfile.TemporaryDirectory() as t:
        for name in ("ref", "sent"): os.mkfifo(f"{t}/{name}")
        ref = subprocess.Popen(f"exec {picture} ref {scene} {w} {h} {fps} {n} > {t}/ref", shell=True)
        sent = subprocess.Popen(f"exec {picture} sent {scene} {w} {h} {ow} {oh} {fps} {kbit} {n} {' '.join(more)} > {t}/sent", shell=True, stderr=subprocess.PIPE, text=True)
        graph = (f"[0:v]scale={w}:{h}:flags={up}[a];[a][1:v]libvmaf=n_threads=4:n_subsample=3:feature=name=float_ssim:log_fmt=json:log_path={t}/log")
        done = subprocess.run([ffmpeg, "-v", "error", "-i", f"{t}/sent", "-i", f"{t}/ref", "-lavfi", graph, "-f", "null", "-"], capture_output=True, text=True)
        said = sent.stderr.read().strip(); sent.wait(); ref.wait()
        if done.returncode or not os.path.exists(f"{t}/log"): return what, None, None, None, done.stderr[-300:] + said
        frames = [f["metrics"] for f in json.load(open(f"{t}/log"))["frames"]]
        # The first tenth of a second is the key picture finding its rate.
        v = sorted(f["vmaf"] for f in frames[2:]); s = [f["float_ssim"] for f in frames[2:]]
        return what, sum(v) / len(v), sum(v[:max(1, len(v) // 20)]) / max(1, len(v) // 20), sum(s) / len(s), said


if __name__ == "__main__":
    with ThreadPoolExecutor(int(os.environ.get("JOBS", 2))) as pool:
        for what, mean, low, ssim, said in pool.map(lambda x: judge(sys.argv[1], sys.argv[2], x), sys.argv[3:]):
            print(f"{what:42} " + (f"vmaf {mean:5.1f} worst {low:5.1f} ssim {ssim:.4f}  " if mean is not None else "") + said, flush=True)
