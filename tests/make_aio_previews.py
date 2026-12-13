#!/usr/bin/env python3
"""
Renders the DaviFilm All-in-One OFX plug-in (through the OFX test host) on the test
chart and saves one labelled picture per View mode plus a contact sheet:
  docs/images/aio_*.jpg  and  docs/images/aio_contact_sheet.jpg
env: OFX_TEST_HOST, OFX_PLUGIN_PATH (as for test_tools.py)
"""
import os, re, subprocess, sys, tempfile
import numpy as np
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import testimage as ti

HOST = os.environ["OFX_TEST_HOST"]
OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, "..", "docs", "images")
TMP = tempfile.mkdtemp(prefix="davifilm_aio_")
src = os.path.join(TMP, "chart.pfm")
ti.write_pfm(src, ti.logc3_encode(ti.to_dwg(ti.scene()) @ np.linalg.inv(ti.AWG3_TO_DWG).T).astype(np.float32))

SHOTS = [
    ("Camera LogC3 (no grade)", None),
    ("All-in-One Final (defaults)", {}),
    ("Final: DV-500T + teal-amber tone", dict(stock=2, shAmt=0.6, hiAmt=0.5, temp=10, contrast=1.1)),
    ("Final: Bleach Bypass", dict(stock=7)),
    ("View Split Before-After", dict(view=1)),
    ("View Halation Only", dict(view=2, halAmount=0.8)),
    ("View Bloom Only", dict(view=3, bloomAmount=0.5)),
    ("View Grain Only", dict(view=4)),
    ("View Grain Test Card", dict(view=5)),
    ("View Difference (film FX)", dict(view=6, bloomAmount=0.3)),
    ("View Halation Mask", dict(view=7)),
    ("View False Color IRE", dict(view=9)),
    ("View False Color Stops", dict(view=10)),
    ("View Greyscale Luma", dict(view=11)),
    ("View Zebra", dict(view=13)),
    ("View Saturation Map", dict(view=18)),
]

thumbs = []
for name, kw in SHOTS:
    if kw is None:
        img = ti.read_pfm(src)
    else:
        out = os.path.join(TMP, "o.pfm")
        subprocess.run([HOST, "render", "com.davifilm.AllInOne", src, out, "0"] + [f"{k}={v}" for k, v in kw.items()], check=True)
        img = ti.read_pfm(out)
    im = Image.fromarray((np.clip(img, 0, 1) * 255 + 0.5).astype(np.uint8))
    d = ImageDraw.Draw(im)
    d.rectangle([0, 0, 8 * len(name) + 12, 22], fill=(0, 0, 0))
    d.text((6, 5), name, fill=(255, 255, 255))
    fn = "aio_" + re.sub(r"[^a-z0-9]+", "_", name.lower()).strip("_") + ".jpg"
    im.save(os.path.join(OUT, fn), quality=80, optimize=True)
    thumbs.append(im.resize((480, 270), Image.LANCZOS))
    print(fn)

cols = 4
sheet = Image.new("RGB", (cols * 480, ((len(thumbs) + cols - 1) // cols) * 270), (20, 20, 20))
for i, t in enumerate(thumbs):
    sheet.paste(t, ((i % cols) * 480, (i // cols) * 270))
sheet.save(os.path.join(OUT, "aio_contact_sheet.jpg"), quality=78, optimize=True)
print("aio_contact_sheet.jpg")
