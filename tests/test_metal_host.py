#!/usr/bin/env python3
"""
The plug-in as DaVinci Resolve on a Mac runs it: GPU images + a Metal command queue in the
render action (tests/ofxhost/host_metal.mm), against the same render on CPU images.
Checks that every effect takes the GPU path and gives the same picture.  macOS only.
env: OFX_TEST_HOST, OFX_PLUGIN_PATH (as test_tools.py)
"""
import os, subprocess, sys, tempfile
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import testimage as ti

HOST = os.environ["OFX_TEST_HOST"]
TMP = tempfile.mkdtemp(prefix="davifilm_metal_")
D = "com.davifilm."
lin = ti.to_dwg(ti.scene())
LOG, DI, VID = (os.path.join(TMP, n) for n in ("log.pfm", "di.pfm", "video.pfm"))
ti.write_pfm(LOG, ti.logc3_encode(lin @ np.linalg.inv(ti.AWG3_TO_DWG).T).astype(np.float32))
ti.write_pfm(DI, ti.di_encode(lin).astype(np.float32))


def render(pid, src, out, metal, args=()):
    r = subprocess.run([HOST, "render", D + pid, src, out, "3"] + list(args), capture_output=True, text=True,
                       env=dict(os.environ, DF_HOST_METAL="1" if metal else "0", DF_PROFILE="1"))
    if r.returncode: raise RuntimeError(f"exit {r.returncode} {r.stderr[-400:]}")
    return ti.read_pfm(out).astype(np.float64), r.stderr


render("Color", LOG, VID, False)
# plug-in, input, settings, runs on the GPU
CASES = [("AllInOne", LOG, [], True), ("AllInOne", LOG, ["bloomAmount=0.4", "gateWeave=0.5", "flicker=0.3"], True),
         ("AllInOne", LOG, ["stock=24"], True), ("AllInOne", LOG, ["outOn=0"], True),
         ("AllInOne", LOG, ["view=1"], False), ("AllInOne", LOG, ["gpu=0"], False),
         ("Color", LOG, [], True), ("Texture", VID, ["bloomAmount=0.3"], True), ("Texture", VID, ["halOn=0", "grainOn=0"], True),
         ("DaviFilm_RapidGrade", LOG, [], True), ("07_DaviFilm_FilmLook", DI, [], True), ("DaviFilm_Halation", DI, [], True),
         ("DaviFilm_Grain", DI, [], True), ("08_DaviFilm_Output", DI, [], True), ("01_DaviFilm_Input", LOG, [], True),
         ("02_DaviFilm_WhiteBalance", DI, ["uiTemp=20"], True), ("03_DaviFilm_Contrast", DI, [], True),
         ("04_DaviFilm_RGB_Mixer", DI, [], True), ("05_DaviFilm_Color_Separation", DI, [], True),
         ("06_DaviFilm_Tone", DI, [], True), ("10_DaviFilm_FilmPrint", DI, [], True)]
fails = 0
for i, (pid, src, args, gpu) in enumerate(CASES):
    try:
        a, _ = render(pid, src, os.path.join(TMP, f"c{i}.pfm"), False, args)
        b, log = render(pid, src, os.path.join(TMP, f"m{i}.pfm"), True, args)
    except RuntimeError as ex:
        print("  FAIL", pid, ex); fails += 1; continue
    e = np.abs(a - b).max(-1)
    over, on = 100 * (e > 1 / 255).mean(), "gpu (enqueued)" in log
    # (the CPU computes the LUT cells it flags as inaccurate exactly, the GPU interpolates: extreme colours differ)
    ok = e.mean() < 1.0e-3 and over < 1.0 and on == gpu
    fails += not ok
    print(f"  {'ok  ' if ok else 'FAIL'} {pid:30s} {' '.join(args):45s} {'GPU' if on else 'CPU'}  max {e.max():.4f}  mean {e.mean():.6f}  >1/255 {over:.3f}%")
print(f"METAL HOST TEST {'FAILED' if fails else 'PASSED'} ({fails})")
sys.exit(1 if fails else 0)
