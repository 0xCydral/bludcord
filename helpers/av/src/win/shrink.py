"""Compiles shrink.hlsl into shrink_shaders.inc: python shrink.py [path to fxc.exe]. On Windows, with its SDK."""
import glob, hashlib, os, subprocess, sys, tempfile

here = os.path.dirname(os.path.abspath(__file__))
source = os.path.join(here, "shrink.hlsl")
fxc = sys.argv[1] if len(sys.argv) > 1 else sorted(glob.glob(r"C:\Program Files (x86)\Windows Kits\10\bin\10.*\x64\fxc.exe"))[-1]
text = open(source, "rb").read().replace(b"\r\n", b"\n")
out = [f"// Made by shrink.py from shrink.hlsl, SHA-256 {hashlib.sha256(text).hexdigest()}.", "#pragma once", "#include <cstdint>"]
for name in ("whole_vs", "across_ps", "down_ps", "y_ps", "uv_ps"):
    with tempfile.TemporaryDirectory() as t:
        made = os.path.join(t, "o")
        subprocess.run([fxc, "/nologo", "/O3", "/WX", "/Qstrip_debug", "/Qstrip_reflect", "/T", name[-2:] + "_5_0", "/E", name, "/Fo", made, source], check=True, stdout=subprocess.DEVNULL)
        b = open(made, "rb").read()
    out.append(f"static const uint8_t k_{name}[] = {{")
    out += ["    " + ", ".join(f"0x{x:02x}" for x in b[i:i + 20]) + "," for i in range(0, len(b), 20)]
    out.append("};")
open(os.path.join(here, "shrink_shaders.inc"), "w", newline="\n").write("\n".join(out) + "\n")
