#!/usr/bin/env python3
"""
DaviFilm test suite.
  1. lint the DCTL sources (OpenCL/Metal safety rules)
  2. compile + run every DCTL through the C++ harness
  3. colour science checks (log round trip, neutral greys, 18% grey level, camera decodes)
  4. optional: render every OFX plug-in through a real OFX host and compare with the DCTL
     (set OFX_TEST_HOST=path/to/ofxtesthost and OFX_PLUGIN_PATH=dir containing DaviFilm.ofx.bundle)
"""
import os, subprocess, sys, tempfile
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import testimage as ti

D = os.path.join(HERE, "..", "dctl", "DaviFilm")
TMP = tempfile.mkdtemp(prefix="davifilm_test_")
fails = 0

def check(cond, msg):
    global fails
    print(("  ok   " if cond else "  FAIL ") + msg)
    if not cond: fails += 1

def dctl(name, src, **kw):
    tag = os.path.basename(src)[:-4] + "_" + "_".join(f"{k}{v}" for k, v in kw.items())
    out = os.path.join(TMP, name + "__" + tag + ".pfm")
    subprocess.run([sys.executable, os.path.join(HERE, "dctl_harness.py"), "run", os.path.join(D, name), src, out]
                   + [f"{k}={v}" for k, v in kw.items()], check=True)
    return out

print("[1] lint")
r = subprocess.run([sys.executable, os.path.join(HERE, "dctl_harness.py"), "lint"])
check(r.returncode == 0, "DCTL lint")

print("[2] build inputs")
lin = ti.to_dwg(ti.scene())
DI = os.path.join(TMP, "di.pfm"); ti.write_pfm(DI, ti.di_encode(lin))
LOGC3 = os.path.join(TMP, "logc3.pfm"); ti.write_pfm(LOGC3, ti.logc3_encode(lin @ np.linalg.inv(ti.AWG3_TO_DWG).T))

inputs = {}
print("[3] every DCTL compiles and runs")
for fn in sorted(f for f in os.listdir(D) if f.endswith(".dctl")):
    src = LOGC3 if fn.startswith("01_") or "RapidGrade" in fn else DI
    if fn.startswith("09_"):
        src = dctl("08_DaviFilm_Output.dctl", DI)
    out = dctl(fn, src)
    img = ti.read_pfm(out)
    inputs[fn] = (src, out)
    check(np.isfinite(img).all(), f"{fn}: finite output, range [{img.min():.3f}, {img.max():.3f}]")

print("[4] colour science")
a1 = ti.read_pfm(inputs["01_DaviFilm_Input.dctl"][1])
check(np.abs(a1 - ti.read_pfm(DI))[:420].max() < 1e-4, "LogC3/AWG3 -> DWG/DI matches reference encode")
for node in ["02_DaviFilm_WhiteBalance.dctl", "03_DaviFilm_Contrast.dctl", "04_DaviFilm_RGB_Mixer.dctl",
             "05_DaviFilm_Color_Separation.dctl", "06_DaviFilm_Tone.dctl"]:
    o = ti.read_pfm(inputs[node][1]); i = ti.read_pfm(DI)
    check(np.abs(o - i).max() < 2e-4, f"{node}: identity at default settings")
out = ti.read_pfm(dctl("08_DaviFilm_Output.dctl", DI))
steps = [out[510, int((k + 0.5) * 960 / 13)] for k in range(13)]
check(all(abs(s[0] - s[1]) < 1e-4 and abs(s[1] - s[2]) < 1e-4 for s in steps), "Output keeps greys neutral")
check(abs(steps[6][1] - 0.42) < 0.01, f"18% grey -> {steps[6][1]:.3f} on Rec.709 (target 0.42)")
check(all(steps[k + 1][1] > steps[k][1] for k in range(12)), "Output tone curve is monotonic")
# Rec.709 input: round trip through Input(Rec.709) + Output should be ~identity
rec = os.path.join(TMP, "rec709.pfm"); ti.write_pfm(rec, out)
rt = ti.read_pfm(dctl("08_DaviFilm_Output.dctl", dctl("01_DaviFilm_Input.dctl", rec, uiCamera=13)))
sel = (out.max(axis=2) < 0.97) & ((out.max(axis=2) - out.min(axis=2)) < 0.12)
err = np.abs(rt - out)[sel]
check(err.max() < 0.01, f"Rec.709 video in -> Output round trip, greys + low saturation (max err {err.max():.4f})")
print(f"       (saturated colours: mean err {np.abs(rt - out).mean():.4f} - expected, output gamut mapping is not invertible)")
# every camera curve: encode 18% grey with the DCTL inverse check (decode must be monotonic, finite)
ramp = np.tile(np.linspace(-0.05, 1.0, 256)[None, :, None], (4, 1, 3)).astype(np.float32)
rp = os.path.join(TMP, "ramp.pfm"); ti.write_pfm(rp, ramp)
for cam in range(14):
    o = ti.read_pfm(dctl("01_DaviFilm_Input.dctl", rp, uiCamera=cam))[0, :, 1]
    check(np.isfinite(o).all() and (np.diff(o) >= -1e-6).all(), f"camera preset {cam}: monotonic decode")
wb = ti.read_pfm(dctl("02_DaviFilm_WhiteBalance.dctl", DI, uiTemp=40))
g = wb[510, int(6.5 * 960 / 13)]
check(g[0] > g[2], "White balance +temperature warms the image")

host = os.environ.get("OFX_TEST_HOST")
if host:
    print("[5] OFX plug-in vs DCTL")
    for fn, (src, dout) in inputs.items():
        pid = "com.davifilm." + fn[:-5]
        o = os.path.join(TMP, "ofx_" + fn + ".pfm")
        srcpfm = src
        extra = []
        if "FilmLook" in fn or "RapidGrade" in fn:
            # grain patterns differ by design (OFX grain plates vs DCTL per-pixel hash): compare without grain
            extra = ["uiGrainAmt=0"]
            dout = dctl(fn, src, uiGrainAmt=0)
        r = subprocess.run([host, "render", pid, srcpfm, o, "0"] + extra, capture_output=True, text=True)
        if r.returncode:
            check(False, f"OFX {pid}: render ({r.stderr.strip()})"); continue
        a, b = ti.read_pfm(o), ti.read_pfm(dout)
        spatial = any(k in fn for k in ("FilmLook", "Halation", "RapidGrade"))
        err = np.abs(a - b)
        if spatial:
            check(np.median(err) < 2e-3 and err.mean() < 0.01, f"OFX {pid}: matches DCTL (gaussian vs spiral blur, mean err {err.mean():.4f})")
        elif "Grain" in fn:
            # the OFX grain reads pre-rendered grain plates (fast), the DCTL hashes per pixel:
            # different random pattern, same picture and same grain strength
            g0, g1 = a - ti.read_pfm(src), b - ti.read_pfm(src)
            check(abs(a.mean() - b.mean()) < 2e-3 and 0.85 < g0.std() / g1.std() < 1.15,
                  f"OFX {pid}: same grain strength as DCTL (std {g0.std():.4f} vs {g1.std():.4f})")
        elif "Inspector" in fn:
            check(err.max() < 1e-4, f"OFX {pid}: identical to DCTL (max err {err.max():.2e})")
        elif "FilmPrint" in fn:
            # steep film print curves: the LUT keeps errors below ~1.5 code values of 8 bits (smooth, invisible)
            check(err.max() < 1.2e-2 and err.mean() < 1e-3, f"OFX {pid}: matches DCTL (3D LUT, max err {err.max():.1e}, mean {err.mean():.1e})")
        else:
            # colour nodes run through a 3D LUT baked from the DCTL code (exact where a LUT would not be)
            check(err.max() < 5e-3 and err.mean() < 5e-4, f"OFX {pid}: matches DCTL (3D LUT, max err {err.max():.1e}, mean {err.mean():.1e})")
else:
    print("[5] OFX test skipped (set OFX_TEST_HOST and OFX_PLUGIN_PATH)")

print("\nRESULT:", "ALL PASSED" if fails == 0 else f"{fails} FAILED")
sys.exit(1 if fails else 0)
