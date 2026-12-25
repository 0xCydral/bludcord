#!/usr/bin/env python3
"""Draws the program's icon into assets/icon: a speech bubble of glass, half full of blood.

    uv run --no-project --with resvg-py --with pillow tools/icon.py            # writes the .svg, .png, .ico and .icns
    uv run --no-project --with resvg-py --with pillow tools/icon.py SHEET.png  # and a picture with all sizes, to look at

Small sizes have a drawing of their own, made in whole pixels: a white rim, and nothing that would be a smudge.
"""
import io, math, os, sys
import resvg_py
from PIL import Image

DEFS = """<radialGradient id="ground" cx=".5" cy=".4" r=".78"><stop offset="0" stop-color="#560916"/><stop offset=".55" stop-color="#25040a"/><stop offset="1" stop-color="#0e0103"/></radialGradient>
<linearGradient id="edge" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#fff" stop-opacity=".7"/><stop offset=".5" stop-color="#ff9aa4" stop-opacity=".25"/><stop offset="1" stop-color="#ff9aa4" stop-opacity=".42"/></linearGradient>
<linearGradient id="blood" gradientUnits="userSpaceOnUse" x1="0" y1="430" x2="0" y2="860"><stop offset="0" stop-color="#f3142f"/><stop offset=".5" stop-color="#c40a22"/><stop offset="1" stop-color="#790314"/></linearGradient>
<linearGradient id="behind" gradientUnits="userSpaceOnUse" x1="0" y1="380" x2="0" y2="620"><stop offset="0" stop-color="#9a0a20"/><stop offset="1" stop-color="#5a0212"/></linearGradient>
<linearGradient id="rim" gradientUnits="userSpaceOnUse" x1="180" y1="180" x2="850" y2="850"><stop offset="0" stop-color="#fff"/><stop offset=".42" stop-color="#ffc9cf" stop-opacity=".78"/><stop offset=".6" stop-color="#ffb4bd" stop-opacity=".7"/><stop offset="1" stop-color="#fff" stop-opacity=".92"/></linearGradient>
<linearGradient id="air" gradientUnits="userSpaceOnUse" x1="0" y1="180" x2="0" y2="480"><stop offset="0" stop-color="#fff" stop-opacity=".16"/><stop offset="1" stop-color="#fff" stop-opacity=".03"/></linearGradient>
<linearGradient id="gleam" gradientUnits="userSpaceOnUse" x1="250" y1="240" x2="520" y2="240"><stop offset="0" stop-color="#fff" stop-opacity=".9"/><stop offset="1" stop-color="#fff" stop-opacity=".12"/></linearGradient>
<filter id="soft" x="-.3" y="-.3" width="1.6" height="1.6"><feGaussianBlur stdDeviation="20"/></filter>
<filter id="far" x="-.3" y="-.3" width="1.6" height="1.6"><feGaussianBlur stdDeviation="30"/></filter>"""


def plate(side, n=5.0):
    """A square with round corners, as the edges of a drop would bend: no corner begins anywhere."""
    half, out = side / 2, []
    for i in range(0, 360, 2):
        x, y = math.cos(math.radians(i)), math.sin(math.radians(i))
        out.append(f"{half + half * math.copysign(abs(x) ** (2 / n), x):.1f} {half + half * math.copysign(abs(y) ** (2 / n), y):.1f}")
    return "M" + "L".join(out) + "Z"


BUBBLE = "M314 176H710A132 132 0 0 1 842 308V588A132 132 0 0 1 710 720H536L382 850A20 20 0 0 1 349 835V720H314A132 132 0 0 1 182 588V308A132 132 0 0 1 314 176Z"
SURFACE = "M120 462C262 366 380 380 512 456S770 558 904 440"
BEHIND = "M120 436C300 506 424 372 574 388S780 470 904 404V900H120Z"


def icon(margin):
    """`margin` is what stays free around the plate, of 1024."""
    k = (1024 - 2 * margin) / 1024
    # Light and dark in the blood, as if it still moved.
    folds = "".join(f'<path d="{d}" fill="none" stroke="{c}" stroke-width="{w}" stroke-linecap="round" opacity="{o}" filter="url(#soft)"/>' for d, c, w, o in (
        ("M130 560C300 450 420 520 540 600S760 720 900 610", "#ff4a5e", 34, .75),
        ("M130 640C300 540 420 610 520 690S740 800 900 700", "#5c0010", 62, .7),
        ("M150 742C300 640 400 690 500 770", "#e8223c", 30, .6)))
    return f'''<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1024 1024"><defs>{DEFS}
<clipPath id="plate"><path d="{plate(1024)}"/></clipPath><clipPath id="inside"><path d="{BUBBLE}"/></clipPath><clipPath id="wet"><path d="{SURFACE}V900H120Z"/></clipPath></defs>
<g transform="translate({margin} {margin}) scale({k:.5f})"><g clip-path="url(#plate)"><rect width="1024" height="1024" fill="url(#ground)"/>
<ellipse cx="512" cy="640" rx="330" ry="210" fill="#c50f28" opacity=".34" filter="url(#far)"/><path d="{BUBBLE}" transform="translate(0 26)" fill="#050001" opacity=".6" filter="url(#soft)"/>
<g clip-path="url(#inside)"><rect width="1024" height="1024" fill="#1d0509"/><rect width="1024" height="1024" fill="url(#air)"/><path d="{BEHIND}" fill="url(#behind)"/>
<g clip-path="url(#wet)"><rect width="1024" height="1024" fill="url(#blood)"/>{folds}</g><path d="{SURFACE}" fill="none" stroke="#ffa9b2" stroke-width="10" opacity=".95"/></g>
<path d="M254 402V320A72 72 0 0 1 326 248H500" fill="none" stroke="url(#gleam)" stroke-width="26" stroke-linecap="round"/>
<path d="{BUBBLE}" fill="none" stroke="url(#rim)" stroke-width="30" stroke-linejoin="round"/></g><path d="{plate(1024)}" fill="none" stroke="url(#edge)" stroke-width="8"/></g></svg>
'''


# For each size: the bubble's left, top, right and bottom, its corner, its rim, and where the tail starts, ends and how far down it goes.
FITTED = {16: (2, 2, 14, 11, 3, 1, 4, 8, 14), 20: (2, 3, 18, 14, 4, 1.5, 5, 10, 17.5), 24: (3, 3, 21, 16, 4.5, 2, 6, 11.5, 21), 32: (4, 4, 28, 22, 6, 2, 8, 15, 28),
          40: (5, 5, 35, 27, 8, 2.5, 10, 19, 35), 48: (6, 6, 42, 33, 9, 3, 12, 23, 42)}


def small(s, margin=0.0):
    """Drawn for this size alone: straight lines lie on whole pixels."""
    l, t, r, b, c, rim, x1, x2, low = FITTED[s]
    h = rim / 2
    l, t, r, b, c = l + h, t + h, r - h, b - h, c - h
    path = f"M{l + c} {t}H{r - c}A{c} {c} 0 0 1 {r} {t + c}V{b - c}A{c} {c} 0 0 1 {r - c} {b}H{x2}L{x1 + h} {low - h}V{b}H{l + c}A{c} {c} 0 0 1 {l} {b - c}V{t + c}A{c} {c} 0 0 1 {l + c} {t}Z"
    w, y, up = r - l, t + (b - t) * .47, (b - t) * .17
    wave = f"M{l} {y}C{l + w * .2} {y - up * 1.4} {l + w * .36} {y - up} {l + w * .5} {y}S{l + w * .8} {y + up * 1.3} {r} {y - up * .3}V{s}H{l}Z"
    k = (s - 2 * margin) / s
    return f'''<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {s} {s}"><defs><clipPath id="i"><path d="{path}"/></clipPath>
<radialGradient id="g" cx=".5" cy=".4" r=".8"><stop offset="0" stop-color="#4f0814"/><stop offset="1" stop-color="#180206"/></radialGradient>
<linearGradient id="b" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#ff2b45"/><stop offset="1" stop-color="#d30d28"/></linearGradient></defs>
<g transform="translate({margin} {margin}) scale({k})"><path d="{plate(s)}" fill="url(#g)"/><path d="{plate(s)}" fill="none" stroke="#ff8d9a" stroke-opacity=".3" stroke-width="{s / 32}"/>
<g clip-path="url(#i)"><rect width="{s}" height="{s}" fill="#5e0b19"/><path d="{wave}" fill="url(#b)"/></g><path d="{path}" fill="none" stroke="#fff" stroke-width="{rim}" stroke-linejoin="round"/></g></svg>'''


def drawn(svg, size):
    # Larger first, then made small: weighed by how much is there, or the edges would get dark.
    big = size * (8 if size <= 64 else 2)
    im = Image.open(io.BytesIO(bytes(resvg_py.svg_to_bytes(svg_string=svg, width=big, height=big)))).convert("RGBA")
    return im.convert("RGBa").resize((size, size), Image.BOX).convert("RGBA")


def main():
    to = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets", "icon")
    os.makedirs(to, exist_ok=True)
    with open(f"{to}/krew.svg", "w", encoding="utf-8", newline="\n") as f:
        f.write(icon(40))
    drawn(icon(40), 512).save(f"{to}/krew.png", optimize=True)
    # Windows shows it edge to edge.
    sizes = [256, 128, 64, 48, 40, 32, 24, 20, 16]
    ico = [drawn(small(s) if s in FITTED else icon(8 if s > 64 else 0), s) for s in sizes]
    ico[0].save(f"{to}/krew.ico", sizes=[(s, s) for s in sizes], append_images=ico[1:])
    # macOS wants the room that Apple's own icons leave.
    mac = [drawn(small(s, s / 26) if s in FITTED else icon(100), s) for s in (1024, 512, 256, 128, 64, 32, 16)]
    mac[0].save(f"{to}/krew.icns", append_images=mac[1:])
    if len(sys.argv) > 1:
        sheet, x = Image.new("RGB", (1240, 700), "#17070a"), 20
        for y, ground in ((430, "#1c1c1e"), (565, "#eef1f6")):
            sheet.paste(ground, (0, y, 1240, y + 125))
        large = drawn(icon(8), 380)
        sheet.paste(large, (24, 24), large)
        for im in ico[1:]:
            for y in (430, 565):
                sheet.paste(im, (x, y + (125 - im.height) // 2), im)
            x += im.width + 24
        x = 430
        for im in reversed(ico[3:]):
            k = {16: 10, 20: 8, 24: 7, 32: 5, 40: 4, 48: 3}[im.width]
            if x + im.width * k > 1235:
                break
            big = im.resize((im.width * k, im.width * k), Image.NEAREST)
            sheet.paste(big, (x, 120), big)
            x += big.width + 24
        sheet.save(sys.argv[1])


if __name__ == "__main__":
    main()
