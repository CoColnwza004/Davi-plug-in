#!/usr/bin/env python3
"""Draws the node tree of the DaviFilm All-in-One PowerGrade (v1.2 workflow)."""
import sys
from PIL import Image, ImageDraw, ImageFont

DF, RES = (170, 110, 40), (70, 95, 130)
nodes = [("01", "DF INPUT", ["DaviFilm All-in-One", "Node Role 1", "camera, exposure, WB,", "contrast  ->  log out"], DF),
         ("02", "BALANCE", ["Resolve primaries", "Offset / Log wheels", "shot matching", "(works on log)"], RES),
         ("03", "SKIN", ["Resolve qualifier", "HSL key on skin", "hue / sat only", ""], RES),
         ("04", "WINDOW", ["Power window", "relight / vignette", "", ""], RES),
         ("05", "CREATIVE", ["Color Warper /", "Hue vs curves", "(optional)", ""], RES),
         ("06", "DF FILM", ["DaviFilm All-in-One", "Node Role 2", "Look Preset, negative,", "print, grain -> Rec.709"], DF),
         ("07", "TRIM", ["Resolve, display", "tiny final trims", "(optional)", ""], (80, 80, 85))]
W, H = 1820, 500
im = Image.new("RGB", (W, H), (28, 28, 30))
d = ImageDraw.Draw(im)
try:
    big = ImageFont.truetype("DejaVuSans-Bold.ttf", 20); small = ImageFont.truetype("DejaVuSans.ttf", 13)
    title = ImageFont.truetype("DejaVuSans-Bold.ttf", 26)
except OSError:
    big = small = title = ImageFont.load_default()
d.text((30, 20), "DaviFilm All-in-One PowerGrade (v1.2) - Color page node tree", fill=(235, 235, 235), font=title)
d.text((30, 58), "Between node 01 and node 06 the picture is DaVinci Wide Gamut / DaVinci Intermediate log: "
       "every Resolve tool in 02-05 works on real light.", fill=(170, 170, 170), font=small)
bw, bh, gap, y, x = 230, 170, 24, 140, 30
d.ellipse((x - 18, y + bh // 2 - 8, x - 2, y + bh // 2 + 8), fill=(80, 200, 80))
for i, (num, name, sub, col) in enumerate(nodes):
    d.rounded_rectangle((x, y, x + bw, y + bh), radius=12, fill=col, outline=(225, 225, 225), width=2)
    d.text((x + 12, y + 10), num, fill=(255, 255, 255), font=big)
    d.text((x + 52, y + 10), name, fill=(255, 255, 255), font=big)
    for k, line in enumerate(sub):
        d.text((x + 12, y + 52 + k * 20), line, fill=(235, 235, 235), font=small)
    if i < len(nodes) - 1:
        d.line((x + bw, y + bh // 2, x + bw + gap, y + bh // 2), fill=(200, 200, 200), width=3)
    x += bw + gap
d.ellipse((x - gap + 2, y + bh // 2 - 8, x - gap + 18, y + bh // 2 + 8), fill=(80, 160, 220))
# legend + notes
d.rectangle((30, 345, 50, 365), fill=DF); d.text((58, 347), "DaviFilm All-in-One (OFX)", fill=(220, 220, 220), font=small)
d.rectangle((280, 345, 300, 365), fill=RES); d.text((308, 347), "Resolve built-in tools", fill=(220, 220, 220), font=small)
notes = ["Project: DaVinci YRGB, timeline Rec.709 Gamma 2.4.  Clip: no input CST / LUT (node 01 decodes the camera log).",
         "Same look on every shot: put node 06 in the TIMELINE node graph (Color page > Clip / Timeline) and keep 01-05 per clip.",
         "Checking exposure: View menu of node 06 (False Color Stops, Greyscale, Zebra ...).  Set View back to Final before rendering.",
         "Speed: Playback > Render Cache > Smart, or right click node 06 > Node Cache.  Grain off while grading, on for the render."]
for k, t in enumerate(notes):
    d.text((30, 385 + k * 24), t, fill=(200, 200, 200), font=small)
im.save(sys.argv[1] if len(sys.argv) > 1 else "aio_powergrade.png")
