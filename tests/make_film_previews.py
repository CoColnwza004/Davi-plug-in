#!/usr/bin/env python3
"""
Contact sheets of the film library of the DaviFilm All-in-One (rendered through the OFX test host):
  docs/images/film_negatives_sheet.jpg   every negative stock (same neutral scan, no grain)
  docs/images/film_prints_sheet.jpg      Vision3 500T through every print stock
  docs/images/film_process_sheet.jpg     Vision3 500T with every development
  docs/images/film_presets_sheet.jpg     every look preset
  docs/images/film_formats_grain.jpg     grain of a 500-speed stock on every film format (UHD frame, 3x crop)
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
TMP = tempfile.mkdtemp(prefix="davifilm_film_")
AIO = "com.davifilm.AllInOne"
TO_AWG3 = np.linalg.inv(ti.AWG3_TO_DWG).T

src = os.path.join(TMP, "chart.pfm")
ti.write_pfm(src, ti.logc3_encode(ti.to_dwg(ti.scene()) @ TO_AWG3).astype(np.float32))

code = open(os.path.join(HERE, "..", "ofx", "src", "DaviFilmAllInOne.cpp")).read()


def options(macro):
    m = re.search(r"#define %s ((?:\"[^\"]*\"\s*\\?\s*)+)" % macro, code)
    return "".join(re.findall(r"\"([^\"]*)\"", m.group(1))).split("|")


STOCKS, PRINTS, PROCESSES, FORMATS = options("STOCKS"), options("PRINTS"), options("PROCESSES"), options("FORMATS")
PRESETS = re.findall(r"^\s*\{\"([^\"]+)\", \d+, \d+, \d+, \d+,", code, re.M)


def render(args, img=src, w=None):
    out = os.path.join(TMP, "o.pfm")
    subprocess.run([HOST, "render", AIO, img, out, "0"] + args, check=True, capture_output=True)
    return ti.read_pfm(out)


def tile(img, label, size=(320, 180)):
    im = Image.fromarray((np.clip(img, 0, 1) * 255 + 0.5).astype(np.uint8)).resize(size, Image.LANCZOS)
    d = ImageDraw.Draw(im)
    d.rectangle([0, size[1] - 16, size[0], size[1]], fill=(0, 0, 0))
    d.text((4, size[1] - 14), label[:52], fill=(255, 255, 255))
    return im


def sheet(tiles, name, cols=6):
    w, h = tiles[0].size
    s = Image.new("RGB", (cols * w, ((len(tiles) + cols - 1) // cols) * h), (20, 20, 20))
    for i, t in enumerate(tiles):
        s.paste(t, ((i % cols) * w, (i // cols) * h))
    s.save(os.path.join(OUT, name), quality=80, optimize=True)
    print(name, len(tiles), "tiles")


base = ["grainOn=0", "bloomOn=0"]
sheet([tile(render(base + [f"stock={i}", "print=7"]), f"{i} {n}") for i, n in enumerate(STOCKS)], "film_negatives_sheet.jpg")
sheet([tile(render(base + ["stock=13", f"print={i}"]), f"{i} {n}") for i, n in enumerate(PRINTS)], "film_prints_sheet.jpg", 4)
sheet([tile(render(base + ["stock=13", f"process={i}"]), f"{i} {n}") for i, n in enumerate(PROCESSES)], "film_process_sheet.jpg", 5)
sheet([tile(render([f"!lookPreset={i}"]), f"{i} {n}") for i, n in enumerate(PRESETS) if i > 0], "film_presets_sheet.jpg", 4)

# grain per film format: flat mid grey UHD frame, 3x crop of the centre
flat = os.path.join(TMP, "flat.pfm")
ti.write_pfm(flat, np.full((540, 3840, 3), 0.391, np.float32))      # DaVinci Intermediate 18% grey
tiles = []
for i, n in enumerate(FORMATS):
    o = render(["camera=0", "stock=13", "print=0", "halOn=0", f"filmFormat={i}", "grainAnimate=0"], flat)
    crop = o[200:320, 1800:2013]
    tiles.append(tile(crop, n, (639, 360)))
sheet(tiles, "film_formats_grain.jpg", 4)
