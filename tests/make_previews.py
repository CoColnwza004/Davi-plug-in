#!/usr/bin/env python3
"""Renders preview images of every DaviFilm DCTL / view mode through the C++ harness."""
import os, re, subprocess, sys, numpy as np
from PIL import Image, ImageDraw
sys.path.insert(0, os.path.dirname(__file__))
import testimage as ti

HERE = os.path.dirname(os.path.abspath(__file__))
D = os.path.join(HERE, "..", "dctl", "DaviFilm")
OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, "..", "docs", "images")
TMP = os.path.join(OUT, "_tmp"); os.makedirs(TMP, exist_ok=True)

def run(dctl, src, dst, **kw):
    subprocess.run([sys.executable, os.path.join(HERE, "dctl_harness.py"), "run", os.path.join(D, dctl), src, dst]
                   + [f"{k}={v}" for k, v in kw.items()], check=True)
    return dst

def t(name): return os.path.join(TMP, name + ".pfm")

ti.write_pfm(t("di"), ti.di_encode(ti.to_dwg(ti.scene())))
lin = ti.to_dwg(ti.scene()) @ np.linalg.inv(ti.AWG3_TO_DWG).T
ti.write_pfm(t("logc3"), ti.logc3_encode(lin))

out = lambda dctl, src, name, **kw: run(dctl, src, t(name), **kw)
OUTN = "08_DaviFilm_Output.dctl"
shots = []
def disp(src, name, **kw):           # DI -> display through node 08
    shots.append((name, run(OUTN, src, t(name + "_d"), **kw)))

shots.append(("00 Camera LogC3 (flat)", t("logc3")))
a1 = out("01_DaviFilm_Input.dctl", t("logc3"), "a1", uiCamera="IN_LOGC3")
disp(a1, "01+08 Log to Rec709 neutral")
a2 = out("02_DaviFilm_WhiteBalance.dctl", a1, "a2", uiTemp=35, uiTint=5)
a3 = out("03_DaviFilm_Contrast.dctl", a2, "a3", uiContrast=1.15, uiSoftclip=0.3)
a4 = out("04_DaviFilm_RGB_Mixer.dctl", a3, "a4", uiGr=0.08, uiGg=0.92)
a5 = out("05_DaviFilm_Color_Separation.dctl", a4, "a5", uiYH=-4, uiYS=-0.1, uiGS=-0.3, uiGH=15, uiBS=0.2)
a6 = out("06_DaviFilm_Tone.dctl", a5, "a6", uiShAmt=0.5, uiHiAmt=0.4, uiFade=0.2)
disp(a6, "02-06 WB Contrast RGB Separation Tone")
for i, stock in enumerate(["Clean Neutral", "DV-250D Daylight", "DV-500T Tungsten", "DV-400 Portrait", "DV-200 Golden",
                           "DV-100 Slide", "DV-800 Night", "Bleach Bypass", "Cross Process", "DV-400 Mono"]):
    f = out("07_DaviFilm_FilmLook.dctl", a1, f"stock{i}", uiStock=i)
    disp(f, f"07 Film {stock}")
for v, name in [(1, "Split Before-After"), (2, "Halation Only"), (3, "Bloom Only"), (4, "Grain Only"),
                (5, "Grain Test Card"), (6, "Difference"), (7, "Halation Mask")]:
    f = out("07_DaviFilm_FilmLook.dctl", a1, f"view{v}", uiView=v, uiBloomAmt=0.4)
    disp(f, f"07 View {name}")
f8 = run(OUTN, out("07_DaviFilm_FilmLook.dctl", a1, "fl"), t("fl8"))
for m, name in [(1, "False Color IRE"), (2, "False Color Stops"), (3, "Greyscale Luma"), (4, "Greyscale Zones"),
                (5, "Zebra"), (6, "Clipping Check"), (10, "Saturation Map")]:
    shots.append((f"09 Inspector {name}", out("09_DaviFilm_Inspector.dctl", f8, f"ins{m}", uiMode=m)))
shots.append(("Rapid Grade one node", out("DaviFilm_RapidGrade.dctl", t("logc3"), "rapid")))
shots.append(("Rapid Grade split view", out("DaviFilm_RapidGrade.dctl", t("logc3"), "rapid2", uiView=1)))

names = []
for name, p in shots:
    d = np.clip(ti.read_pfm(p), 0, 1)
    im = Image.fromarray((d * 255 + 0.5).astype(np.uint8))
    ImageDraw.Draw(im).rectangle([0, 0, 8 * len(name) + 12, 22], fill=(0, 0, 0))
    ImageDraw.Draw(im).text((6, 5), name, fill=(255, 255, 255))
    fn = re.sub(r"[^a-z0-9]+", "_", name.lower()).strip("_") + ".jpg"
    im.save(os.path.join(OUT, fn), quality=80, optimize=True); names.append(fn)
import shutil; shutil.rmtree(TMP, ignore_errors=True)
print("\n".join(names))
