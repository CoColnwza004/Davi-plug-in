#!/usr/bin/env python3
"""Draws the DaviFilm PowerGrade node tree diagram (docs + powergrade folder)."""
import sys
from PIL import Image, ImageDraw, ImageFont

nodes = [("01", "INPUT", "Camera Log -> DWG/DI", (90, 90, 110)),
         ("02", "WB", "White Balance + Exposure", (70, 110, 150)),
         ("03", "CONTRAST", "Log contrast / pivot", (80, 120, 90)),
         ("04", "RGB", "RGB Mixer / channels", (150, 70, 70)),
         ("05", "SEPARATION", "6-vector HSL", (140, 100, 50)),
         ("06", "TONE", "Split tone / fade", (60, 120, 130)),
         ("07", "FILM LOOK", "Stock + halation + grain", (170, 110, 40)),
         ("08", "OUTPUT", "DWG/DI -> Rec.709", (90, 90, 110)),
         ("09", "INSPECTOR", "False color (off)", (60, 60, 60))]
W, H = 1800, 420
im = Image.new("RGB", (W, H), (28, 28, 30))
d = ImageDraw.Draw(im)
try:
    big = ImageFont.truetype("DejaVuSans-Bold.ttf", 20); small = ImageFont.truetype("DejaVuSans.ttf", 13)
    title = ImageFont.truetype("DejaVuSans-Bold.ttf", 26)
except OSError:
    big = small = title = ImageFont.load_default()
d.text((30, 20), "DaviFilm PowerGrade - serial node tree (Color page)", fill=(235, 235, 235), font=title)
d.text((30, 58), "Working space between 01 and 08: DaVinci Wide Gamut / DaVinci Intermediate (scene referred log)",
       fill=(170, 170, 170), font=small)
bw, bh, gap, y = 178, 150, 16, 150
x = 30
d.ellipse((x - 18, y + bh // 2 - 8, x - 2, y + bh // 2 + 8), fill=(80, 200, 80))
for i, (num, name, sub, col) in enumerate(nodes):
    dash = i == 8
    d.rounded_rectangle((x, y, x + bw, y + bh), radius=12, fill=col if not dash else (40, 40, 40),
                        outline=(220, 220, 220) if not dash else (120, 120, 120), width=2)
    d.text((x + 12, y + 12), num, fill=(255, 255, 255), font=big)
    d.text((x + 12, y + 48), name, fill=(255, 255, 255), font=big)
    for k, line in enumerate(sub.split(" + ") if len(sub) > 20 else [sub]):
        d.text((x + 12, y + 90 + k * 18), line if k == 0 else "+ " + line, fill=(230, 230, 230), font=small)
    if i < len(nodes) - 1:
        d.line((x + bw, y + bh // 2, x + bw + gap, y + bh // 2), fill=(200, 200, 200), width=3)
    x += bw + gap
d.ellipse((x - gap + 2, y + bh // 2 - 8, x - gap + 18, y + bh // 2 + 8), fill=(80, 160, 220))
d.text((30, 330), "Timeline: DaVinci YRGB, colour space Rec.709 Gamma 2.4.  Clip: no input CST (node 01 does the decode).",
       fill=(200, 200, 200), font=small)
d.text((30, 352), "Node 09 is a viewing tool - disable it (Ctrl/Cmd+D) before rendering.  Grain + halation live in node 07.",
       fill=(200, 200, 200), font=small)
im.save(sys.argv[1] if len(sys.argv) > 1 else "node_tree.png")
