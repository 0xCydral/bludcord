#!/usr/bin/env python3
"""Cuts the letters in assets/fonts/ from the files of Open Mono Kinky (SIL Open Font License).

    fonts.py FOLDER_WITH_THE_WOFF2_FILES

Needs fonttools and brotli; only for another font or another cut. Every script stays; from all but the one that code is
set in goes what a terminal draws its lines and boxes with. The condensed ones are for heads in capitals only, which are set wider apart: that is in
the letters themselves, since the toolkit sets every letter as far as its file says."""
import os
import sys
from fontTools import subset
from fontTools.ttLib import TTFont

HERE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets", "fonts")
CUTS = {"mono": ("Regular", 0), "strong": ("Bold", 0), "head": ("CondensedBold", 50), "cap": ("CondensedMedium", 70)}
LEAVE = [(0x2500, 0x25ff), (0x2800, 0x28ff), (0xe000, 0xf8ff), (0x1fb00, 0x1fbff), (0x2300, 0x23ff), (0x1cc00, 0x1ceff)]
KEEP = [0x25a0, 0x25a1, 0x25aa, 0x25ab, 0x25b2, 0x25b6, 0x25ba, 0x25bc, 0x25c0, 0x25c6, 0x25cb, 0x25cf, 0x2318, 0x2325]


def cut(source, name, wider):
    font = TTFont(source)
    left = {c for c in font.getBestCmap() if c in KEEP or name == "mono" or not any(a <= c <= b for a, b in LEAVE)}
    options = subset.Options(layout_features=["ccmp", "locl", "mark", "mkmk"], name_IDs=["*"], notdef_outline=True, hinting=False, flavor=None)
    cutter = subset.Subsetter(options)
    cutter.populate(unicodes=left)
    cutter.subset(font)
    if wider:
        widths, glyphs = font["hmtx"], font["glyf"]
        for g in font.getGlyphOrder():
            across, side = widths[g]
            if across == 0:
                continue
            widths[g] = (across + wider, side + wider // 2)
            outline = glyphs[g]
            if outline.isComposite():
                for part in outline.components:
                    # The parts were moved themselves, if they are as wide as a letter.
                    if font["hmtx"][part.glyphName][0] == 0:
                        part.x += wider // 2
            elif outline.numberOfContours > 0:
                outline.coordinates.translate((wider // 2, 0))
        for g in font.getGlyphOrder():
            if glyphs[g].numberOfContours != 0:
                glyphs[g].recalcBounds(glyphs)
    path = os.path.join(HERE, name + ".ttf")
    # Not packed any more: Windows reads nothing else from a file.
    font.flavor = None
    font.save(path)
    print(f"{name}.ttf: {len(left)} signs, {os.path.getsize(path)} bytes")


for name, (file, wider) in CUTS.items():
    cut(os.path.join(sys.argv[1], f"OpenMonoKinky-{file}.woff2"), name, wider)
