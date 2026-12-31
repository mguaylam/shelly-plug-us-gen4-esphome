#!/usr/bin/env python3
"""Draws every file of this folder. Needs fonttools, ImageMagick and the Montserrat font.

Usage: generate.py [folder with Montserrat-Bold.otf and Montserrat-Medium.otf]
"""
import math, pathlib, subprocess, sys
from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen
from fontTools.ttLib import TTFont

FONTS = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else "/usr/share/fonts/julietaula-montserrat-fonts")
OUT = pathlib.Path(__file__).parent
NIGHT, SNOW = "#0f172a", "#f8fafc"
ON_DARK, ON_LIGHT = ("#38bdf8", "#4ade80"), ("#0284c7", "#16a34a")  # shell blue, home green
LEFT, RIGHT, PEAK, FLOOR, EAVES, WIDTH = 44, 196, 28, 204, 96, 11


def mark(blue, green):
    """One line in a 240 x 240 square: shell, floor, wall, roof, antenna."""
    cx, cy, turns, tight, steps = 128, 148, 1.62, 0.165, 150
    shell = []
    for i in range(steps + 1):
        t = (1 - i / steps) * turns * 2 * math.pi
        r = (FLOOR - cy) * math.exp(-tight * t)
        shell.append(f"{cx + r * math.cos(math.pi / 2 + t):.1f} {cy + r * math.sin(math.pi / 2 + t):.1f}")
    line = (
        "M" + "L".join(shell)
        + f"H{RIGHT - 14}Q{RIGHT} {FLOOR} {RIGHT} {FLOOR - 14}V{EAVES}L128 {PEAK + 6}Q120 {PEAK - 1} 112 {PEAK + 6}L{LEFT} {EAVES}"
        + f"V126H{LEFT + 20}V145H{LEFT}V164H{LEFT + 20}V183H{LEFT}V{FLOOR}"
    )
    paint, defs = blue, ""
    if blue != green:
        paint = "url(#u)"
        defs = (f'<defs><linearGradient id="u" gradientUnits="userSpaceOnUse" x1="120" y1="150" x2="60" y2="40">'
                f'<stop offset="0" stop-color="{blue}"/><stop offset="1" stop-color="{green}"/></linearGradient></defs>')
    return (f'{defs}<path d="{line}" fill="none" stroke="{paint}" stroke-width="{WIDTH}" '
            f'stroke-linecap="round" stroke-linejoin="round"/>')


def text(words, weight, size, x, y, fill):
    font = TTFont(FONTS / f"Montserrat-{weight}.otf")
    glyphs, names, k = font.getGlyphSet(), font.getBestCmap(), size / font["head"].unitsPerEm
    pen = SVGPathPen(glyphs, ntos=lambda v: f"{v:.1f}".rstrip("0").rstrip("."))
    for char in words:
        glyph = glyphs[names[ord(char)]]
        glyph.draw(TransformPen(pen, (k, 0, 0, -k, x, y)))
        x += glyph.width * k
    return f'<path fill="{fill}" d="{pen.getCommands()}"/>', x


def lockup(colors, ink, arrow):
    """Mark, name and "Shelly OS -> ESPHome". Returns the drawing and its right edge."""
    name, x1 = text("Unshell", "Bold", 92, 265, 120, ink)
    old, x2 = text("Shelly OS", "Medium", 30, 270, 174, colors[0])
    new, x3 = text("ESPHome", "Medium", 30, x2 + 70, 174, colors[1])
    tip = (f'<path d="M{x2 + 18:.0f} 163.5h32m-10-10 10 10-10 10" fill="none" stroke="{arrow}" stroke-width="4" '
           f'stroke-linecap="round" stroke-linejoin="round"/>')
    return mark(*colors) + name + old + tip + new, max(x1, x3)


def save(name, w, h, body, png=None):
    path = OUT / f"{name}.svg"
    path.write_text(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {w} {h}" role="img" aria-label="Unshell">{body}</svg>\n')
    if png:
        subprocess.run(["magick", "-background", "none", "-density", str(96 * png / w), str(path),
                        "-resize", f"{png}x", "-strip", str(path.with_suffix(".png"))], check=True)


dark, right = lockup(ON_DARK, SNOW, "#cbd5e1")
light, _ = lockup(ON_LIGHT, NIGHT, "#475569")
w = round(right)
save("logo", 240, 240, f'<rect width="240" height="240" rx="52" fill="{NIGHT}"/>{mark(*ON_DARK)}', 512)
save("mark-on-dark", 240, 240, mark(*ON_DARK), 512)
save("mark-on-light", 240, 240, mark(*ON_LIGHT), 512)
save("mark-black", 240, 240, mark("#000", "#000"))
save("mark-white", 240, 240, mark("#fff", "#fff"))
save("wordmark-on-dark", w + 20, 240, dark, 1200)
save("wordmark-on-light", w + 20, 240, light, 1200)
save("banner", w + 105, 280, f'<rect width="{w + 105}" height="280" rx="24" fill="{NIGHT}"/><g transform="translate(45 20)">{dark}</g>', 1500)
k = 1.45
line, end = text("For the Shelly Plug US Gen4", "Medium", 34, 0, 0, "#94a3b8")
save("social-preview", 1280, 640, f'<rect width="1280" height="640" fill="{NIGHT}"/>'
     f'<g transform="translate({(1280 - (w - 38) * k) / 2 - 38 * k:.1f} 110) scale({k})">{dark}</g>'
     f'<g transform="translate({(1280 - end) / 2:.1f} 540)">{line}</g>', 1280)
