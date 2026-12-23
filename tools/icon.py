#!/usr/bin/env python3
"""Draws the program's icon into assets/icon: the drop from the page for signing in, turned so that its tip is
the tail of a speech bubble. Needs Pillow, and rsvg-convert of librsvg.

    tools/icon.py            # writes the .svg, .png, .ico and .icns

Small sizes have a drawing of their own: a larger face, and nothing that would be a smudge.
"""
import io, math, os, subprocess
from PIL import Image

INK = "#14060a"
DEFS = """<defs>
<radialGradient id="body" cx=".40" cy=".52" r=".72"><stop offset="0" stop-color="#ff2540"/><stop offset=".5" stop-color="#e8102e"/><stop offset="1" stop-color="#a00420"/></radialGradient>
<linearGradient id="shade" x1="0" x2="1" y1=".3" y2=".6"><stop offset=".55" stop-color="#70001a" stop-opacity="0"/><stop offset="1" stop-color="#70001a" stop-opacity=".55"/></linearGradient>
<radialGradient id="low" cx=".45" cy="1" r=".4"><stop offset="0" stop-color="#ff6070" stop-opacity=".55"/><stop offset="1" stop-color="#ff6070" stop-opacity="0"/></radialGradient>
<radialGradient id="glow" cx=".5" cy=".6" r=".55"><stop offset="0" stop-color="#d0102c" stop-opacity=".55"/><stop offset="1" stop-color="#d0102c" stop-opacity="0"/></radialGradient>
<linearGradient id="dark" x1="0" x2="0" y1="0" y2="1"><stop offset="0" stop-color="#1c1416"/><stop offset="1" stop-color="#070606"/></linearGradient>
<filter id="soft" x="-1" y="-1" width="3" height="3"><feGaussianBlur stdDeviation="9"/></filter>
</defs>"""


def bubble(cx, cy, r, reach=1.62):
    """A round drop whose tip points down and to the left: it leaves the circle along its tangent and bends to the tip."""
    at, half = math.radians(135), math.radians(62)
    ux, uy = math.cos(at), math.sin(at)
    tip = (cx + ux * r * reach, cy + uy * r * reach)
    near = (tip[0] - ux * r * .22, tip[1] - uy * r * .22)
    (ax, ay), (bx, by) = ((cx + math.cos(at + k) * r, cy + math.sin(at + k) * r) for k in (-half, half))
    (ox, oy), (px, py) = ((-math.sin(at + k) * s * r * .5, math.cos(at + k) * s * r * .5) for k, s in ((-half, 1), (half, -1)))
    f = lambda *v: " ".join(f"{n:.1f}" for n in v)
    return f"M{f(ax, ay)} C{f(ax + ox, ay + oy, *near, *tip)} C{f(*near, bx + px, by + py, bx, by)} A{r} {r} 0 1 1 {f(ax, ay)}Z"


def face(cx, cy, w, small):
    out, big = "", 1.45 if small else 1
    for k in (-1, 1):
        x, rx, ry = cx + k * w * .2, w * .068 * big, w * .097 * big
        out += f'<ellipse cx="{x:.1f}" cy="{cy}" rx="{rx:.1f}" ry="{ry:.1f}" fill="{INK}"/>'
        if not small:
            out += f'<circle cx="{x - rx * .25:.1f}" cy="{cy - ry * .38:.1f}" r="{rx * .48:.1f}" fill="#fff"/>'
            out += f'<ellipse cx="{cx + k * w * .345:.1f}" cy="{cy + w * .135:.1f}" rx="{w * .075:.1f}" ry="{w * .045:.1f}" fill="#ff98a0" opacity=".6" filter="url(#soft)"/>'
    a, b = (.17, .30) if small else (.105, .215)
    side = .11 if small else .085
    return out + f'<path d="M{cx - w * side:.1f} {cy + w * a:.1f} Q{cx} {cy + w * b:.1f} {cx + w * side:.1f} {cy + w * a:.1f}" fill="none" stroke="{INK}" stroke-width="{w * (.06 if small else .034):.1f}" stroke-linecap="round"/>'


def icon(margin, small=False):
    """`margin` is what stays free around the plate, of 1024."""
    cx, cy, r = (536, 480, 350) if small else (540, 474, 318)
    path, side = bubble(cx, cy, r), 1024 - 2 * margin
    (ax, ay), (bx, by) = ((cx + math.cos(math.radians(d)) * r * .8, cy + math.sin(math.radians(d)) * r * .8) for d in (188, 262))
    plate = f'<rect x="56" y="56" width="912" height="912" rx="206" fill="url(#%s)"/>'
    art = plate % "dark" + plate % "glow" + "".join(f'<path d="{path}" fill="url(#{g})"/>' for g in ("body", "shade", "low"))
    if not small:
        art += f'<path d="M{ax:.1f} {ay:.1f} A{r * .8:.1f} {r * .8:.1f} 0 0 1 {bx:.1f} {by:.1f}" fill="none" stroke="#fff" stroke-width="{r * .105:.1f}" stroke-linecap="round" opacity=".88"/>'
    art += face(cx, cy + 6, r * 1.887, small)
    k = side / 912
    return f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1024 1024">{DEFS}<g transform="translate({margin} {margin}) scale({k:.5f}) translate(-56 -56)">{art}</g></svg>\n'


def drawn(svg, size):
    png = subprocess.run(["rsvg-convert", "-w", str(size), "-h", str(size)], input=svg.encode(), stdout=subprocess.PIPE, check=True).stdout
    return Image.open(io.BytesIO(png)).convert("RGBA")


to = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets", "icon")
os.makedirs(to, exist_ok=True)
whole = icon(40)
open(f"{to}/bludcord.svg", "w").write(whole)
drawn(whole, 512).save(f"{to}/bludcord.png", optimize=True)
# Windows shows it edge to edge.
sizes = [256, 128, 64, 48, 32, 24, 20, 16]
ico = [drawn(icon(8, s <= 32), s) for s in sizes]
ico[0].save(f"{to}/bludcord.ico", sizes=[(s, s) for s in sizes], append_images=ico[1:])
# macOS wants the room that Apple's own icons leave.
mac = [drawn(icon(100 if s > 32 else 40, s <= 32), s) for s in (1024, 512, 256, 128, 64, 32, 16)]
mac[0].save(f"{to}/bludcord.icns", append_images=mac[1:])
