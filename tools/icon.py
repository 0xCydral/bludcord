#!/usr/bin/env python3
"""Draws the program's icon into assets/icon: a speech bubble of glass, half full of blood. `krew-moving.svg` is the same with the blood
in it moving, for the README; whoever asks for less motion sees it still.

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


# Light and dark in the blood, as if it still moved: a line, its colour, how wide it is and how much of it is there.
FOLDS = (("M130 560C300 450 420 520 540 600S760 720 900 610", "#ff4a5e", 34, .75),
         ("M130 640C300 540 420 610 520 690S740 800 900 700", "#5c0010", 62, .7),
         ("M150 742C300 640 400 690 500 770", "#e8223c", 30, .6))


def inside(behind, surface, folds, wet="wet"):
    """The air, the blood behind and the blood in front, as lines or as what moves in them."""
    lines = "".join(f'<path d="{d}" fill="none" stroke="{c}" stroke-width="{w}" stroke-linecap="round" opacity="{o}" filter="url(#soft)">{m}</path>' for (d, m), (_, c, w, o) in zip(folds, FOLDS))
    return f'''<path d="{behind[0]}" fill="url(#behind)">{behind[1]}</path>
<g clip-path="url(#{wet})"><rect width="1024" height="1024" fill="url(#blood)"/>{lines}</g><path d="{surface[0]}" fill="none" stroke="#ffa9b2" stroke-width="10" opacity=".95">{surface[1]}</path>'''


def icon(margin):
    """`margin` is what stays free around the plate, of 1024."""
    return whole(margin, f'<clipPath id="wet"><path d="{SURFACE}V900H120Z"/></clipPath>', inside((BEHIND, ""), (SURFACE, ""), [(f[0], "") for f in FOLDS]))


def whole(margin, more, blood):
    k = (1024 - 2 * margin) / 1024
    return f'''<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1024 1024"><defs>{DEFS}
<clipPath id="plate"><path d="{plate(1024)}"/></clipPath><clipPath id="inside"><path d="{BUBBLE}"/></clipPath>{more}</defs>
<g transform="translate({margin} {margin}) scale({k:.5f})"><g clip-path="url(#plate)"><rect width="1024" height="1024" fill="url(#ground)"/>
<ellipse cx="512" cy="640" rx="330" ry="210" fill="#c50f28" opacity=".34" filter="url(#far)"/><path d="{BUBBLE}" transform="translate(0 26)" fill="#050001" opacity=".6" filter="url(#soft)"/>
<g clip-path="url(#inside)"><rect width="1024" height="1024" fill="#1d0509"/><rect width="1024" height="1024" fill="url(#air)"/>{blood}</g>
<path d="M254 402V320A72 72 0 0 1 326 248H500" fill="none" stroke="url(#gleam)" stroke-width="26" stroke-linecap="round"/>
<path d="{BUBBLE}" fill="none" stroke="url(#rim)" stroke-width="30" stroke-linejoin="round"/></g><path d="{plate(1024)}" fill="none" stroke="url(#edge)" stroke-width="8"/></g></svg>
'''


# ---- the blood moves ----

# It sloshes as in a glass: a few waves that stand, each with its own time, so that crest and trough come and go. After `LOOP` seconds
# each has gone up and down a whole number of times, so that the end is the beginning. How high, how often in that time, and from when.
LOOP, POSES = 6, 48
FRONT = ((50, 2, 0.0), (27, 3, 0.9), (13, 4, 2.1), (7, 5, 0.4))
BACK = ((-38, 2, 0.5), (24, 3, 2.6), (-12, 4, 0.2))


def heights(path):
    """The height of a line of bends, for any place from left to right."""
    import re
    n = [float(x) for x in re.findall(r"-?[\d.]+", path.split("V")[0])]
    p = list(zip(n[::2], n[1::2]))
    parts = [p[:4]]
    if len(p) > 4:
        parts.append([p[3], (2 * p[3][0] - p[2][0], 2 * p[3][1] - p[2][1]), p[4], p[5]])
    dots = []
    for a, b, c, d in parts:
        for i in range(101):
            t = i / 100
            dots.append(tuple((1 - t) ** 3 * a[j] + 3 * (1 - t) ** 2 * t * b[j] + 3 * (1 - t) * t * t * c[j] + t ** 3 * d[j] for j in (0, 1)))

    def at(x):
        for (x0, y0), (x1, y1) in zip(dots, dots[1:]):
            if x <= x1:
                return y0 + (y1 - y0) * (x - x0) / max(x1 - x0, 1e-6)
        return dots[-1][1]
    return at


def pose(path, waves, much, t, x0=120, x1=904, n=8):
    """The line as it stands at `t` from 0 to 1, in `n` bends."""
    rest = heights(path)

    def at(x):
        u = min(max((x - 182) / 660, -.1), 1.1)
        h = sum(a * math.cos(2 * math.pi * (often * t) + from_) * math.cos((i + 1) * math.pi * u) for i, (a, often, from_) in enumerate(waves))
        # Crests are narrow and troughs are wide.
        return rest(x) - much * (h + h * h * .0042)
    step = (x1 - x0) / n
    xs = [x0 + step * i for i in range(n + 1)]
    slopes = [(at(x + 4) - at(x - 4)) / 8 for x in xs]
    out = f"M{xs[0]:.0f} {at(xs[0]):.0f}C"
    return out + " ".join(f"{a + step / 3:.0f} {at(a) + p * step / 3:.0f} {b - step / 3:.0f} {at(b) - q * step / 3:.0f} {b:.0f} {at(b):.0f}" for a, b, p, q in zip(xs, xs[1:], slopes, slopes[1:]))


def moving(margin):
    """The icon with its blood moving, without a seam; still for whoever wants that."""
    def turn(path, waves, much, poses=POSES, tail="", **more):
        all_ = [pose(path, waves, much, i / poses, **more) + tail for i in range(poses + 1)]
        return all_[0], f'<animate attributeName="d" dur="{LOOP}s" repeatCount="indefinite" values="{";".join(all_)}"/>'
    front = turn(SURFACE, FRONT, 1, tail="V900H120Z")
    folds = [turn(FOLDS[0][0], FRONT, .8, 24, x0=130, x1=900, n=6), turn(FOLDS[1][0], FRONT, .6, 24, x0=130, x1=900, n=6), turn(FOLDS[2][0], FRONT, .45, 24, x0=150, x1=500, n=3)]
    still = inside((BEHIND, ""), (SURFACE, ""), [(f[0], "") for f in FOLDS])
    more = f'''<clipPath id="wet"><path d="{SURFACE}V900H120Z"/></clipPath><clipPath id="wave"><path d="{front[0]}">{front[1]}</path></clipPath>
<style>.still{{display:none}}@media (prefers-reduced-motion:reduce){{.still{{display:inline}}.moving{{display:none}}}}</style>'''
    return whole(margin, more, f'<g class="still">{still}</g><g class="moving">{inside(turn(BEHIND, BACK, 1, tail="V900H120Z"), front, folds, "wave")}</g>')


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
    with open(f"{to}/krew-moving.svg", "w", encoding="utf-8", newline="\n") as f:
        f.write(moving(40))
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
