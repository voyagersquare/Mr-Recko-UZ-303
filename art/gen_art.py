#!/usr/bin/env python3
"""
Generates the printed artwork of the Mr. Recko UZ-303 as SVG and rasterises
it with Inkscape.  Outputs (art/build/):

  plate_print.svg/png   silk-screen print on the brushed aluminium plate
  labels.svg/png        legends printed on top of the rubber keys / pads
  body_print.svg/png    embossed grey legends on the black housing

The PNGs are used as textures by blender_build.py.
"""
import os
import subprocess
import sys
import math

from PIL import ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import layout as L  # noqa: E402

OUT = os.path.join(HERE, "build")
SCALE = 3  # raster scale (px per panel px)

FONT_FILES = {
    ("FreeSans", "bold", False): "/usr/share/fonts/truetype/freefont/FreeSansBold.ttf",
    ("FreeSans", "bold", True): "/usr/share/fonts/truetype/freefont/FreeSansBoldOblique.ttf",
    ("FreeSans", "normal", False): "/usr/share/fonts/truetype/freefont/FreeSans.ttf",
    ("Inter Display", "900", False): "/usr/share/fonts/opentype/inter/InterDisplay-Black.otf",
    ("Inter Display", "800", False): "/usr/share/fonts/opentype/inter/InterDisplay-ExtraBold.otf",
    ("Inter", "400", False): "/usr/share/fonts/opentype/inter/Inter-Regular.otf",
}

INK_BLACK = "#151517"
INK_RED = "#ee0a2e"
INK_RED_TEXT = "#d8091f"
INK_WHITE = "#f1eeea"
KEY_TEXT = "#24242c"


def esc(s):
    return s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")


def text_width(s, size, weight="bold", italic=False, family="FreeSans"):
    path = FONT_FILES[(family, weight, italic)]
    f = ImageFont.truetype(path, 200)
    return f.getlength(s) * size / 200.0


class Svg:
    def __init__(self):
        self.items = []

    def add(self, s):
        self.items.append(s)

    def rect(self, r, fill, rx=0, stroke=None, sw=0, opacity=1.0):
        x0, y0, x1, y1 = r
        st = f' stroke="{stroke}" stroke-width="{sw}"' if stroke else ""
        self.add(f'<rect x="{x0}" y="{y0}" width="{x1 - x0}" height="{y1 - y0}" rx="{rx}" '
                 f'fill="{fill}" fill-opacity="{opacity}"{st}/>')

    def line(self, x0, y0, x1, y1, color, w):
        self.add(f'<line x1="{x0}" y1="{y0}" x2="{x1}" y2="{y1}" stroke="{color}" stroke-width="{w}"/>')

    def text(self, s, x, base, size, color, anchor="start", weight="bold", italic=False,
             width=None, family="FreeSans", ls=0.0, heavy=0.5):
        """Draw text. If width is given the text is horizontally scaled to exactly that width."""
        nat = text_width(s, size, weight, italic, family) + ls * max(0, len(s) - 1)
        sx = 1.0 if width is None else width / nat
        w = nat * sx
        if anchor == "middle":
            x0 = x - w / 2
        elif anchor == "end":
            x0 = x - w
        else:
            x0 = x
        style = "italic" if italic else "normal"
        self.add(f'<text transform="translate({x0:.2f},{base:.2f}) scale({sx:.4f},1)" '
                 f'font-family="{family}" font-weight="{weight}" font-style="{style}" '
                 f'font-size="{size}" letter-spacing="{ls}" fill="{color}" stroke="{color}" '
                 f'stroke-width="{heavy / sx:.3f}" stroke-linejoin="round">{esc(s)}</text>')

    def fit(self, s, x0, x1, base, size, color, **kw):
        self.text(s, x0, base, size, color, width=x1 - x0, **kw)

    def save(self, name, w=L.PANEL_W, h=L.PANEL_H):
        path = os.path.join(OUT, name)
        with open(path, "w") as f:
            f.write(f'<?xml version="1.0" encoding="UTF-8"?>\n'
                    f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" '
                    f'viewBox="0 0 {w} {h}">\n')
            f.write("\n".join(self.items))
            f.write("\n</svg>\n")
        return path


def expand(r, d):
    return (r[0] - d, r[1] - d, r[2] + d, r[3] + d)


# ---------------------------------------------------------------------------
# Plate print
# ---------------------------------------------------------------------------
def plate_print():
    s = Svg()

    # ---- header (brand) ----------------------------------------------------
    # emblem: rounded square with a stylised "R" (own design)
    s.rect((91, 56, 116, 82), "none", rx=3, stroke=INK_BLACK, sw=2.6)
    s.add(f'<path d="M98 77 V61 H106.5 Q111.5 61 111.5 65.8 Q111.5 70.4 106.5 70.4 H98 '
          f'M105 70.4 L111.5 77" fill="none" stroke="{INK_BLACK}" stroke-width="2.8" '
          f'stroke-linejoin="round" stroke-linecap="round"/>')
    s.text(L.BRAND, 121, 82, 33, INK_BLACK, width=118, family="Inter Display", weight="900", ls=1)
    s.text(L.MODEL_NAME, 406, 82, 27, INK_BLACK, width=168, family="Inter", weight="400")
    s.text(L.MODEL_NO, 593, 81, 25, INK_BLACK, width=90, family="Inter Display", weight="800")

    # ---- black upper panel ------------------------------------------------
    s.rect(L.BLACK_PANEL, INK_BLACK, rx=1.5)

    s.fit("VOLUME", 123, 209, 120, 18, INK_WHITE)
    s.fit("EFFECTS CONTROL", 368, 555, 113, 19, INK_RED_TEXT)
    s.line(252, 107.5, 364, 107.5, INK_RED, 2.6)
    s.line(560, 105.5, 672, 105.5, INK_RED, 2.6)
    s.fit("CTRL 1", 292, 342, 127, 13, INK_WHITE)
    s.fit("CTRL 2", 437, 488, 127, 13, INK_WHITE)
    s.fit("CTRL 3/MFX", 558, 649, 127, 13, INK_WHITE)

    # volume scale: 11 white ticks
    cx, cy, _ = L.KNOBS["volume"]
    for i in range(11):
        a = math.radians(-150 + 30 * i)
        r0, r1 = 57.5, 63.5
        s.line(cx + r0 * math.sin(a), cy - r0 * math.cos(a), cx + r1 * math.sin(a), cy - r1 * math.cos(a),
               INK_WHITE, 3)
    s.fit("MIN", 116, 139, 268, 11.5, INK_WHITE)
    s.fit("MAX", 194, 221, 268, 11.5, INK_WHITE)

    # CTRL knobs: 21 red ticks each
    for k in ("ctrl1", "ctrl2", "ctrl3"):
        cx, cy, _ = L.KNOBS[k]
        for i in range(21):
            a = math.radians(-150 + 15 * i)
            r0, r1 = 56, 63
            s.line(cx + r0 * math.sin(a), cy - r0 * math.cos(a), cx + r1 * math.sin(a), cy - r1 * math.cos(a),
                   INK_RED, 3.8)

    s.fit("CUTOFF", 288, 347, 271, 14, INK_WHITE)
    s.fit("TIME/START", 279, 355, 282, 11.5, INK_WHITE)
    s.fit("RESONANCE", 418, 507, 271, 14, INK_WHITE)
    s.fit("BPM/END", 433, 492, 282, 11.5, INK_WHITE)
    s.fit("PEAK", 518, 550, 282, 11.5, INK_WHITE)
    s.fit("DRIVE", 585, 629, 271, 14, INK_WHITE)
    s.fit("LEVEL", 588, 627, 282, 11.5, INK_WHITE)

    s.line(100, 287.5, 675, 287.5, INK_WHITE, 2.2)
    s.line(100, 414.5, 675, 414.5, INK_WHITE, 2.2)
    s.line(345.5, 402, 345.5, 414, INK_WHITE, 2.2)
    s.line(569.5, 310, 569.5, 400, INK_WHITE, 2.6)

    s.fit("BPM/VALUE", 135, 246, 305, 16, INK_WHITE)
    s.fit("DSP EFFECTS", 380, 479, 305, 13, INK_WHITE, italic=True)
    s.fit("SAMPLE EDIT", 575, 670, 304, 13, INK_WHITE)

    # button wells in the black panel
    for bid, r, label, style, lit in L.BUTTONS:
        if style in ("dsp", "edit"):
            s.rect(expand(r, 3.2), "#2c2c31", rx=5)

    # MFX list
    for i, name in enumerate(L.MFX_LIST):
        col, row = divmod(i, 4)
        num = str(i + 1)
        x = L.MFX_COL_X[col]
        y = L.MFX_ROW_Y[row]
        if col == 2 and i + 1 < 10:
            x += 5
        s.text(f"{num} {name}", x, y, 11.6, INK_WHITE)

    # ---- silver area ----------------------------------------------------
    s.rect((90, 506, 556, 557), INK_RED, rx=6)
    s.fit("PATTERN", 123, 218, 529.5, 15, INK_WHITE)
    s.fit("SEQUENCER", 123, 235, 546, 15, INK_WHITE)
    s.rect((345, 520, 484, 548), "#f6f4ef", rx=2)
    s.fit("CTRL 3", 352, 390, 538.5, 12, INK_BLACK)
    s.fit("CTRL 2 = BPM ADJ", 351, 447, 570, 12, INK_BLACK)
    s.fit("EFFECT GRAB", 605, 684, 507, 11.5, INK_BLACK, italic=True)
    s.line(90, 574.5, 683, 574.5, INK_BLACK, 2.6)

    # LONG / LO-FI legend
    s.rect((280, 584, 287.5, 589.5), INK_RED)
    s.fit("LONG", 293, 323, 591, 11, INK_BLACK)
    sx, sy = 283.8, 598.2
    s.add(f'<circle cx="{sx}" cy="{sy}" r="2.6" fill="none" stroke="{INK_RED}" stroke-width="1.2"/>')
    for i in range(8):
        a = math.radians(i * 45)
        s.line(sx + 3.7 * math.cos(a), sy + 3.7 * math.sin(a), sx + 5.4 * math.cos(a), sy + 5.4 * math.sin(a),
               INK_RED, 1.0)
    s.fit("LO-FI", 293, 322, 602.5, 11, INK_BLACK)

    s.fit("CURRENT PAD", 177, 253, 607, 11, INK_BLACK)
    s.rect((263, 606, 683, 648), INK_RED, rx=6)
    s.fit("SAMPLE MODE", 412, 533, 602, 16, INK_RED_TEXT)

    s.fit("SAMPLING", 217, 301, 668, 15, INK_RED_TEXT)
    s.rect((176, 672, 255, 725), INK_RED, rx=5)
    s.rect((254, 685, 271, 712), INK_BLACK)
    s.rect((98, 677, 160, 720), INK_BLACK, rx=4)
    s.fit("PATTERN REC", 176, 254, 737, 11, INK_RED_TEXT)
    s.fit("START POINT", 350, 428, 672, 11, INK_BLACK)
    s.fit("END POINT", 357, 420, 735, 11, INK_BLACK)
    s.fit("BANK", 537, 582, 667, 16, INK_BLACK)
    s.rect((434, 671, 683, 725), INK_BLACK, rx=6)
    s.line(558, 680, 558, 718, INK_WHITE, 3)
    s.fit("INTERNAL", 465, 525, 736, 11, INK_BLACK)
    s.fit("CARD", 606, 640, 736, 11, INK_BLACK)
    s.line(90, 741.5, 683, 741.5, INK_BLACK, 2.6)

    s.line(90, 961.5, 248, 961.5, INK_BLACK, 2.2)
    s.line(404, 961.5, 562, 961.5, INK_BLACK, 2.2)
    s.fit("SAMPLE/PATTERN", 250, 402, 971, 13, INK_BLACK)

    # wells around keys/pads on the silver area
    for bid, r, label, style, lit in L.BUTTONS:
        if style == "key":
            s.rect(expand(r, 2.4), "#26262b", rx=5)
        elif style in ("pad", "ext"):
            s.rect(expand(r, 2.0), "#2a2a2f", rx=7)

    return s.save("plate_print.svg")


# ---------------------------------------------------------------------------
# Key legends
# ---------------------------------------------------------------------------
def labels():
    s = Svg()
    for bid, r, label, style, lit in L.BUTTONS:
        x0, y0, x1, y1 = r
        w, h = x1 - x0, y1 - y0
        cx = (x0 + x1) / 2
        lines = label.split("\n")
        if style in ("dsp", "edit", "key"):
            italic = style == "dsp"
            size = 13.2 if len(lines) == 1 else 12.6
            if bid.startswith("bank_"):
                size = 17
            lh = size * 0.93
            cap = size * 0.72
            block = cap + lh * (len(lines) - 1)
            base0 = (y0 + y1) / 2 - block / 2 + cap
            for i, ln in enumerate(lines):
                nat = text_width(ln, size, "bold", italic)
                wmax = w * 0.86
                s.text(ln, cx, base0 + i * lh, size, KEY_TEXT, anchor="middle", italic=italic,
                       width=min(nat, wmax) if nat > wmax else None)
        elif style == "pad":
            if bid == "hold":
                s.text("HOLD", cx, y0 + 29, 21, "#1c1c22", anchor="middle", width=66, heavy=1.0)
            else:
                w0 = text_width(label, 35)
                s.text(label, cx, y0 + 34, 35, "#1c1c22", anchor="middle", width=w0 * 0.9, heavy=1.8)
        elif style == "ext":
            s.text("EXT", cx, y0 + 33, 21, "#b9bdc9", anchor="middle")
            s.text("SOURCE", cx, y0 + 50, 21, "#b9bdc9", anchor="middle", width=70)
    return s.save("labels.svg")


# ---------------------------------------------------------------------------
# Housing legends
# ---------------------------------------------------------------------------
def body_print():
    s = Svg()
    g = "#5c5c63"
    s.fit("IN-LINE-OUT", 95, 180, 28, 10.5, g)
    s.fit("MIDI IN", 443, 480, 28, 10.5, g)
    s.fit("POWER ON", 540, 606, 28, 10.5, g)
    s.fit("DC IN", 654, 689, 28, 10.5, g)
    s.fit("PHONES", 60, 113, 1034, 10.5, g)
    s.fit("MEMORY CARD", 276, 375, 1026, 10.5, g)
    s.add(f'<path d="M321 1035 L329 1035 L325 1030 Z" fill="none" stroke="{g}" stroke-width="1.2"/>')
    s.fit("MIC LEVEL", 534, 600, 1031, 10.5, g)
    s.fit("MIC", 655, 680, 1031, 10.5, g)
    return s.save("body_print.svg")


def rasterise(svg):
    png = svg[:-4] + ".png"
    subprocess.run(["inkscape", svg, "--export-type=png", f"--export-filename={png}",
                    f"--export-width={L.PANEL_W * SCALE}", "--export-background-opacity=0"],
                   check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    print("wrote", png)


if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    for svg in (plate_print(), labels(), body_print()):
        rasterise(svg)
