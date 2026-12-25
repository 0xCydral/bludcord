#!/usr/bin/env python3
"""Makes krew.exe of what `blood build --emit-ir --target x86_64-pc-windows-msvc` wrote, on Linux or on Windows.

    windows.py IR_FOLDER OUT.exe VERSION
    windows.py --here OUT.exe VERSION

Blood writes LLVM IR, and with it the C of every package. This compiles both with clang, and links them with the libraries of
Visual Studio, the icon and the version. --here lets the Blood of this computer write the code first (`blood` on the path, or its
place in BLOOD; clang in BLOOD_CC or on the path).

On Linux it needs clang, lld and llvm (on the path, with or without a number, or in the folder LLVM names) and, in the folder WINSDK
names, the headers and libraries of Windows, which windows_sdk.py packs once on a Windows. On Windows it takes those of Visual Studio.

Blood 0.0.23 also runs on Windows, and --here built all of Krew there with it: about 90 seconds for the code and 50 for the rest on a
PC with 16 threads, after a first fetch of its packages that took minutes on a slow line. What it keeps goes to its own cache, not
into the checkout; BLOOD_CACHE_DIR says where.
"""
import atexit, concurrent.futures, json, os, re, shutil, subprocess, sys, tempfile

root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
# Of the C library only the part that belongs to Visual Studio is linked in: every Windows has the rest.
LIBS = """advapi32 bcrypt d2d1 d3d12 dcomp dwmapi dwrite dxgi dxguid gdi32 imm32 kernel32 legacy_stdio_definitions libcmt libvcruntime ole32
    oleaut32 sapi shell32 synchronization ucrt user32 uuid windowscodecs ws2_32""".split()


def tool(name):
    """clang, lld-link or llvm-rc: of the folder LLVM names, or on the path, also with a number behind it."""
    if at := os.environ.get("LLVM"):
        return os.path.join(at, name)
    return next((found for n in (name, *(f"{name}-{v}" for v in range(23, 18, -1))) if (found := shutil.which(n))), name)


def packed(obj):
    """What clang and the linker are told of the headers and libraries in WINSDK, where there is no Visual Studio."""
    top = os.path.abspath(os.environ.get("WINSDK") or sys.exit("WINSDK has to name the folder with what windows_sdk.py packed"))
    # Linux tells large letters from small ones and Windows' headers do not care: this list has clang find each name either way.
    roots, heads = [], []
    for name in ("vc", "ucrt", "shared", "um"):
        at = os.path.join(top, "include", name)
        if not os.path.isdir(at):
            sys.exit(f"{at} is missing")
        # After the folder clang has of its own, whose headers for the processor these would hide.
        heads += ["-idirafter", at]
        for d, _, files in os.walk(at):
            roots.append({"name": d, "type": "directory", "contents": [{"name": f, "type": "file", "external-contents": os.path.join(d, f)} for f in files]})
    overlay = os.path.join(obj, "names.yaml")
    with open(overlay, "w") as f:
        json.dump({"version": 0, "case-sensitive": False, "roots": roots}, f)
    return ["-nostdlibinc", "-ivfsoverlay", overlay, *heads], ["/LIBPATH:" + os.path.join(top, "lib")]


def studio():
    """The environment that Visual Studio's own prompt has."""
    where = os.path.join(os.environ["ProgramFiles(x86)"], "Microsoft Visual Studio", "Installer", "vswhere.exe")
    at = subprocess.run([where, "-latest", "-products", "*", "-requires", "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property", "installationPath"],
                        capture_output=True, text=True, check=True).stdout.strip()
    out = subprocess.run(f'"{at}\\VC\\Auxiliary\\Build\\vcvars64.bat" >nul && set', shell=True, capture_output=True, text=True, check=True).stdout
    return dict(l.split("=", 1) for l in out.splitlines() if "=" in l)


def written_here(to):
    """The code, written by the Blood of this computer."""
    blood = os.environ.get("BLOOD") or shutil.which("blood") or sys.exit("no blood on the path; BLOOD can say where it is")
    for words in (["pkg", "fetch"], ["build", "--release", "krew.main", "--emit-ir", "--target", "x86_64-pc-windows-msvc", "-o", to]):
        done = subprocess.run([blood, *words], cwd=root, stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding="utf-8", errors="replace")
        if done.returncode:
            sys.exit((done.stdout + done.stderr)[-8000:])
    return to


def main():
    ir, exe, version = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2]), sys.argv[3]
    if sys.argv[1] == "--here":
        made = tempfile.mkdtemp(prefix="krew-ir-")
        atexit.register(shutil.rmtree, made, ignore_errors=True)
        ir = written_here(os.path.join(made, "ir"))
    obj = tempfile.mkdtemp(prefix="krew-obj-")
    # Several hundred objects: they go with the end of this, however it ends.
    atexit.register(shutil.rmtree, obj, ignore_errors=True)
    env, heads, libs = (studio(), [], []) if os.name == "nt" else (None, *packed(obj))
    clang = tool("clang")

    def run(words, at=None):
        done = subprocess.run(words, env=env, cwd=at, capture_output=True, text=True)
        return done.returncode, " ".join(words[-3:]) + "\n" + done.stdout + done.stderr

    jobs, flags, own = [], [], []
    for line in open(os.path.join(ir, "MANIFEST.txt"), encoding="utf-8"):
        key, _, rest = line.strip().partition(": ")
        if key == "cflags":
            flags = rest.split()
        elif key == "native-cflags":
            own = rest.split()
        elif key == "native-src":
            name = rest.split()[0]
            top = os.path.join(ir, *name.split("/")[:2])
            dirs = [f"-I{d}" for d in (top, os.path.join(top, "win"), os.path.join(top, "mac")) if os.path.isdir(d)]
            jobs.append([clang, "-c", *own, *heads, *dirs, os.path.join(ir, name), "-o", os.path.join(obj, name.replace("/", "_") + ".obj")])
        elif m := re.match(r"(\d{4}-\S+\.ll) \d", line):
            jobs.append([clang, "-c", *flags, os.path.join(ir, m[1]), "-o", os.path.join(obj, m[1] + ".obj")])

    # C first: it is where something can be wrong.
    for part in ([j for j in jobs if not j[-3].endswith(".ll")], [j for j in jobs if j[-3].endswith(".ll")]):
        bad = 0
        with concurrent.futures.ThreadPoolExecutor(os.cpu_count()) as pool:
            for code, said in pool.map(run, part):
                if code or "warning:" in said:
                    print("\n".join(l for l in said.splitlines() if "error:" in l or "warning:" in l)[:8000])
                bad += code != 0
        if bad:
            sys.exit(f"{bad} of {len(part)} were not compiled")

    rc = os.path.join(obj, "krew.rc")
    numbers = ",".join(version.split(".") + ["0"])
    icon = os.path.join(root, "assets", "icon", "krew.ico").replace("\\", "/")
    with open(rc, "w") as f:
        f.write(f'''1 ICON "{icon}"
1 24 "{os.path.join(root, "tools", "release", "windows.manifest").replace(chr(92), "/")}"
1 VERSIONINFO FILEVERSION {numbers} PRODUCTVERSION {numbers} FILEOS 0x40004 FILETYPE 1
BEGIN
  BLOCK "StringFileInfo" BEGIN BLOCK "040904b0" BEGIN
    VALUE "FileDescription", "Krew"
    VALUE "ProductName", "Krew"
    VALUE "FileVersion", "{version}"
    VALUE "ProductVersion", "{version}"
    VALUE "OriginalFilename", "krew.exe"
  END END
  BLOCK "VarFileInfo" BEGIN VALUE "Translation", 0x409, 1200 END
END
''')
    # Named without their folder: what begins with a slash could be taken for a switch.
    code, said = run([tool("llvm-rc"), "/no-preprocess", "/FO", "krew.res", "krew.rc"], obj)
    if code:
        sys.exit(said)

    with open(os.path.join(obj, "all.rsp"), "w") as f:
        f.write("\n".join(f'"{n}"' for n in sorted(os.listdir(obj)) if n.endswith((".obj", ".res"))))
    os.makedirs(os.path.dirname(exe), exist_ok=True)
    code, said = run([tool("lld-link"), "/NOLOGO", "/Brepro", "/SUBSYSTEM:WINDOWS", "/ENTRY:mainCRTStartup", "/STACK:8388608", *(f"/NODEFAULTLIB:{l}" for l in ("msvcrt", "vcruntime", "libucrt")), "/OPT:REF", "/OPT:SAFEICF",
                      "/DEBUG:NONE", "/MANIFEST:NO", f"/OUT:{exe}", *libs, *(f"{l}.lib" for l in LIBS), "@all.rsp"], obj)
    if code:
        sys.exit(said[:20000])
    print(f"{exe}: {os.path.getsize(exe) >> 20} MB")


if __name__ == "__main__":
    main()
