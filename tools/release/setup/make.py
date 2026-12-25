#!/usr/bin/env python3
"""Packs Krew's setup for Windows out of a stage and the setup project ("Living liquid").

    make.py VERSION --stage DIR --setup DIR [-o FILE] [--pack PROGRAM] [--trial NAME]

The stage is what windows_package.py puts together. DIR of --setup has ui/bin/setup.exe, core/build/pack.exe and art/out. Runs on Linux
too, with a pack of its own (--pack). --trial makes one with a name of its own that cannot reach an installed Krew; it takes over only from
the trial of the Inno setup (/DTry). The icon is Krew's, the pictures are the setup project's: its window computes the same liquid live, and
begins with exactly this picture.
"""
import argparse, os, re, shutil, struct, subprocess, sys, tempfile

here = os.path.dirname(os.path.abspath(__file__))
root = os.path.dirname(os.path.dirname(os.path.dirname(here)))
PICTURES = ["flow.jpg", "flow_blur.jpg", "flow_cold.jpg", "flow_cold_blur.jpg", "thread.jpg", "manifest.json"]


def large_png(ico):
    """The 256 pixel picture in an icon file, which is a PNG as it is."""
    data = open(ico, "rb").read()
    for i in range(struct.unpack_from("<H", data, 4)[0]):
        w, _, _, _, _, _, size, at = struct.unpack_from("<BBBBHHII", data, 6 + 16 * i)
        if w == 0 and data[at:at + 8] == b"\x89PNG\r\n\x1a\n":
            return data[at:at + size]
    sys.exit(f"make: {ico} has no PNG of 256 pixels")


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("version")
    p.add_argument("--stage", required=True)
    p.add_argument("--setup", required=True)
    p.add_argument("-o", "--out")
    p.add_argument("--pack")
    p.add_argument("--trial")
    a = p.parse_args()
    if not re.fullmatch(r"\d+(?:\.\d+)+", a.version):
        sys.exit(f"make: {a.version!r} is not a version")
    pack = a.pack or os.path.join(a.setup, "core", "build", "pack.exe")
    stub, art = os.path.join(a.setup, "ui", "bin", "setup.exe"), os.path.join(a.setup, "art", "out")
    icon = os.path.join(root, "assets", "icon", "krew.ico")
    missing = [x for x in (pack, stub, icon, *(os.path.join(art, n) for n in PICTURES + ["setup.ico"]), os.path.join(a.stage, "krew.exe")) if not os.path.isfile(x)]
    if missing:
        sys.exit("make: missing: " + ", ".join(missing))
    out = os.path.abspath(a.out or f"Krew-{a.trial + '-' if a.trial else ''}{a.version}-setup.exe")
    with tempfile.TemporaryDirectory(prefix="krew-setup-") as work:
        product, pictures = os.path.join(work, "krew"), os.path.join(work, "pictures")
        os.makedirs(product)
        os.makedirs(pictures)
        shutil.copyfile(os.path.join(here, "product.json"), os.path.join(product, "product.json"))
        with open(os.path.join(product, "LICENSE.txt"), "w", encoding="utf-8", newline="\r\n") as f:
            # The window breaks the lines itself, so a paragraph is one line.
            words = "\n\n".join(open(name, encoding="utf-8").read().strip() for name in (os.path.join(here, "licence-head.txt"), os.path.join(root, "LICENSE")))
            f.write("\n\n".join(" ".join(p.split()) for p in words.split("\n\n") if p.strip()) + "\n")
        shutil.copyfile(icon, os.path.join(product, "app.ico"))
        shutil.copyfile(os.path.join(art, "setup.ico"), os.path.join(product, "setup.ico"))
        for n in PICTURES:
            shutil.copyfile(os.path.join(art, n), os.path.join(pictures, n))
        with open(os.path.join(pictures, "app-256.png"), "wb") as f:
            f.write(large_png(icon))
        words = [pack, product, stub, "-o", out, "--version", a.version, "--stage", os.path.abspath(a.stage), "--pictures", pictures]
        if a.trial:
            words += ["--trial", a.trial, "--trial-replaces", os.path.join(here, "trial-replaces.json")]
        done = subprocess.run(words)
    if done.returncode:
        sys.exit(done.returncode)
    print(f"{out}: {os.path.getsize(out) / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
