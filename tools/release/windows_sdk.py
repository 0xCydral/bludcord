#!/usr/bin/env python3
"""Packs what windows.py needs of Visual Studio and the Windows SDK, so that Linux can compile and link krew.exe.

    windows_sdk.py OUT.tar.xz      on a Windows with Visual Studio (C++) and the SDK; reads only
    then on Linux: mkdir winsdk && tar -xJf OUT.tar.xz -C winsdk && export WINSDK=$PWD/winsdk

Headers of the C library and of Windows, and the libraries windows.py names, for x64. They are Microsoft's and under the licence of
Visual Studio: for machines of whoever has that, never into the repository or a release.
"""
import io, os, sys, tarfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from windows import LIBS, studio


def main():
    env = {k.upper(): v for k, v in studio().items()}
    vc = env["VCTOOLSINSTALLDIR"]
    kit, version = env["WINDOWSSDKDIR"], env["WINDOWSSDKVERSION"].strip("\\")
    heads = {"vc": os.path.join(vc, "include"), **{n: os.path.join(kit, "Include", version, n) for n in ("ucrt", "shared", "um")}}
    libs = [os.path.join(vc, "lib", "x64"), *(os.path.join(kit, "Lib", version, n, "x64") for n in ("ucrt", "um"))]
    named = {f"{l}.lib" for l in LIBS} | {"oldnames.lib", "legacy_stdio_wide_specifiers.lib"}  # the last two are asked for by headers
    count = 0
    with tarfile.open(sys.argv[1], "w:xz", preset=6) as t:
        for name, top in heads.items():
            for at, _, files in os.walk(top):
                for f in files:
                    if name == "vc" and at != top or not f.lower().endswith((".h", ".inl", ".inc")) and name != "vc":
                        continue
                    # Linux tells large letters from small ones, and nobody writes these names as they are: all are small there.
                    t.add(os.path.join(at, f), f"include/{name}/" + os.path.relpath(os.path.join(at, f), top).replace("\\", "/").lower())
                    count += 1
        for top in libs:
            for f in os.listdir(top):
                if f.lower() in named:
                    named.discard(f.lower())
                    t.add(os.path.join(top, f), "lib/" + f.lower())
        said = f"Visual Studio's C tools {os.path.basename(vc.rstrip(chr(92)))}, Windows SDK {version}\n".encode()
        info = tarfile.TarInfo("VERSION.txt")
        info.size = len(said)
        t.addfile(info, io.BytesIO(said))
    if named:
        sys.exit("not found: " + " ".join(sorted(named)))
    print(f"{sys.argv[1]}: {count} headers, {os.path.getsize(sys.argv[1]) >> 20} MB; {said.decode().strip()}")


if __name__ == "__main__":
    main()
