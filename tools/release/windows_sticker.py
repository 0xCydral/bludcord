#!/usr/bin/env python3
"""Makes bludcord-sticker.exe on Windows, of what helpers/sticker/build.sh names: windows_sticker.py OUTDIR

Needs meson and ninja, clang and lld-link. Tries the program with one small sticker at the end.
"""
import hashlib, io, json, os, re, shutil, struct, subprocess, sys, tarfile, tempfile, urllib.request
from windows import root, studio

out = os.path.abspath(sys.argv[1])
here = os.path.join(root, "helpers", "sticker")
recipe = open(os.path.join(here, "build.sh"), encoding="utf-8").read()
url, wanted = re.search(r"^URL=(\S+)", recipe, re.M)[1], re.search(r"^SUM=(\S+)", recipe, re.M)[1]
options = re.findall(r"-D[a-z_]+=\S*", recipe)
got = urllib.request.urlopen(url, timeout=120).read()
if hashlib.sha256(got).hexdigest() != wanted:
    sys.exit("ThorVG: wrong checksum")

work = tempfile.mkdtemp(prefix="bludcord-sticker-")
tarfile.open(fileobj=io.BytesIO(got)).extractall(work, filter="data")
src, made = os.path.join(work, os.path.basename(url).removesuffix(".tar.xz")), os.path.join(work, "build")
env = {**studio(), "CC": "cl", "CXX": "cl"}


def run(*words):
    done = subprocess.run(words, env=env, capture_output=True, text=True)
    if done.returncode:
        sys.exit(f"{words[0]}: {(done.stdout + done.stderr)[-6000:]}")


run("meson", "setup", made, src, "--buildtype=release", "-Db_vscrt=mt", *options)
run("ninja", "-C", made)
exe, obj = os.path.join(out, "bludcord-sticker.exe"), os.path.join(work, "sticker.obj")
run("clang", "-c", "-std=gnu17", "-Wall", "-Wextra", "-O2", "-fms-runtime-lib=static", "-DTVG_STATIC", "-D_CRT_SECURE_NO_WARNINGS", "--target=x86_64-pc-windows-msvc",
    "-isystem", os.path.join(src, "src", "bindings", "capi"), os.path.join(here, "sticker.c"), "-o", obj)
run("lld-link", "/NOLOGO", "/Brepro", "/SUBSYSTEM:CONSOLE", "/OPT:REF", f"/OUT:{exe}", obj, os.path.join(made, "src", "libthorvg-1.a"))
os.makedirs(os.path.join(out, "licenses"), exist_ok=True)
shutil.copy(os.path.join(src, "LICENSE"), os.path.join(out, "licenses", "thorvg.txt"))

still = lambda k: {"a": 0, "k": k}
square = {"v": "5.5.2", "fr": 30, "ip": 0, "op": 30, "w": 100, "h": 100, "ddd": 0, "assets": [], "layers": [{
    "ddd": 0, "ind": 1, "ty": 4, "sr": 1, "ip": 0, "op": 30, "st": 0, "bm": 0,
    "ks": {"o": still(100), "r": still(0), "p": still([50, 50, 0]), "a": still([0, 0, 0]), "s": still([100, 100, 100])},
    "shapes": [{"ty": "gr", "it": [{"ty": "rc", "d": 1, "p": still([0, 0]), "s": still([60, 60]), "r": still(0)}, {"ty": "fl", "c": still([1, 0, 0, 1]), "o": still(100), "r": 1},
                                   {"ty": "tr", "p": still([0, 0]), "a": still([0, 0]), "s": still([100, 100]), "r": still(0), "o": still(100)}]}]}]}
drawn = subprocess.run([exe, "64", "10", "0"], input=json.dumps(square).encode(), capture_output=True, timeout=30).stdout
n, w, h, _ = struct.unpack("<4I", drawn[:16])
middle = drawn[16 + (h // 2 * w + w // 2) * 4:][:4]
if len(drawn) != 16 + n * w * h * 4 or middle != b"\xff\0\0\xff":
    sys.exit(f"the sticker came out wrong: {n} of {w}x{h}, {len(drawn)} bytes, {middle}")
print(f"{exe}: {os.path.getsize(exe) >> 10} KB, {n} frames of {w}x{h}")
