#!/usr/bin/env python3
"""Makes title_data.blood: the outlines of BLUDCORD in the program's own heaviest letters.

    tools/title.py > apps/bludcord/blood/title_data.blood

Needs fonttools; only for another word or font. One unit is a thousandth of the letters' size, y goes
down from the top of the capitals.
"""
import os

from fontTools.pens.recordingPen import DecomposingRecordingPen
from fontTools.ttLib import TTFont

WORD, CAP = "BLUDCORD", 690
FONT = TTFont(f"{os.path.dirname(os.path.abspath(__file__))}/../assets/fonts/black.ttf")
GLYPHS, NAMES = FONT.getGlyphSet(), FONT.getBestCmap()


def rings(c, left):
    """A letter's closed lines, its curves as three straight pieces each."""
    pen = DecomposingRecordingPen(GLYPHS)
    GLYPHS[NAMES[ord(c)]].draw(pen)
    ring = []
    for op, args in pen.value:
        if op == "moveTo":
            ring = [args[0]]
        elif op == "lineTo":
            ring.append(args[0])
        elif op == "qCurveTo":
            offs, end = args[:-1], args[-1]
            for i, o in enumerate(offs):
                to = tuple((o[k] + offs[i + 1][k]) / 2 for k in (0, 1)) if i + 1 < len(offs) else end
                a = ring[-1]
                ring += [tuple((1 - t) ** 2 * a[k] + 2 * t * (1 - t) * o[k] + t * t * to[k] for k in (0, 1)) for t in (1 / 3, 2 / 3, 1)]
        elif op == "closePath":
            yield [(round(x + left), round(CAP - y)) for x, y in ring]


def main():
    lines, left, starts = [], 0, []
    for c in WORD:
        starts.append(left)
        for ring in rings(c, left):
            lines += [(*p, *q) for p, q in zip(ring, ring[1:] + ring[:1]) if p[1] != q[1]]
        left += GLYPHS[NAMES[ord(c)]].width
    print("/// The outlines of the title, made by tools/title.py.\nnamespace bludcord\n")
    print(f"pub const TITLE_W: f32 = {left}.0\npub const TITLE_CAP: f32 = {CAP}.0\npub const LETTERS: u64 = {len(WORD)}\n")
    print("/// Every line of them that is not level: from across and down, to across and down.")
    flat = [str(v) for l in lines for v in l]
    print(f"pub const TITLE_LINES: [i16; {len(flat)}] = [")
    for i in range(0, len(flat), 32):
        print("    " + ", ".join(flat[i:i + 32]) + ("," if i + 32 < len(flat) else ""))
    print("]")


main()
