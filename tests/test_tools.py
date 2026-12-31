#!/usr/bin/env python3
"""
DaviFilm tool-by-tool test of the OFX plug-in, rendered through a real OFX host
(tests/ofxhost).  Every tool is checked for what it is supposed to DO, not only
that it runs:

  A  All-in-One == the node-by-node PowerGrade (DCTL chain 01 -> 08)
  B  each section of the All-in-One (input, white balance, contrast, RGB mixer,
     colour separation, tone, film stock, halation, bloom, grain, output)
  C  every View / Inspector mode (false colour, greyscale, zebra, split, ...)
  D  the separate PowerGrade nodes, Grain / Halation and RapidGrade
  E  robustness: every parameter at its min / max, every menu entry, odd sizes
  F  speed (frames per second, HD and UHD)

env: OFX_TEST_HOST=.../ofxtesthost  OFX_PLUGIN_PATH=dir containing DaviFilm.ofx.bundle
usage: test_tools.py [--quick]      (--quick skips the parameter sweep and the speed test)
"""
import hashlib, os, re, subprocess, sys, tempfile, time
from concurrent.futures import ThreadPoolExecutor
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import testimage as ti

HOST = os.environ.get("OFX_TEST_HOST")
if not HOST or not os.environ.get("OFX_PLUGIN_PATH"):
    sys.exit("set OFX_TEST_HOST and OFX_PLUGIN_PATH")
QUICK = "--quick" in sys.argv
D = os.path.join(HERE, "..", "dctl", "DaviFilm")
TMP = tempfile.mkdtemp(prefix="davifilm_tools_")
AIO = "com.davifilm.AllInOne"
fails, passes = [], 0


def check(cond, msg):
    global passes
    print(("  ok   " if cond else "  FAIL ") + msg)
    if cond: passes += 1
    else: fails.append(msg)


def section(t):
    print("\n[" + t + "]")


# ---------------------------------------------------------------------------
#  rendering helpers
# ---------------------------------------------------------------------------
_cache = {}


def ofx(pid, src, frame=0, **kw):
    key = (pid, src, frame, tuple(sorted(kw.items())))
    if key in _cache: return _cache[key]
    out = os.path.join(TMP, "o_" + hashlib.md5(repr(key).encode()).hexdigest() + ".pfm")
    r = subprocess.run([HOST, "render", pid, src, out, str(frame)] + [f"{k}={v}" for k, v in kw.items()],
                       capture_output=True, text=True)
    if r.returncode:
        raise RuntimeError(f"{pid} {kw}: exit {r.returncode} {r.stderr.strip()}")
    img = ti.read_pfm(out).astype(np.float64)
    _cache[key] = img
    return img


def aio(src, frame=0, **kw): return ofx(AIO, src, frame, **kw)


def dctl(name, src, **kw):
    out = os.path.join(TMP, "d_" + hashlib.md5(repr((name, src, sorted(kw.items()))).encode()).hexdigest() + ".pfm")
    if not os.path.exists(out):
        subprocess.run([sys.executable, os.path.join(HERE, "dctl_harness.py"), "run", os.path.join(D, name), src, out]
                       + [f"{k}={v}" for k, v in kw.items()], check=True)
    return out


def params(pid):
    r = subprocess.run([HOST, "params", pid], capture_output=True, text=True, check=True)
    out = []
    for line in r.stdout.splitlines():
        n, t, d, lo, hi, nopt = line.split()
        if t in ("double", "int", "bool", "choice"):
            out.append((n, t, float(d), float(lo), float(hi), int(nopt)))
    return out


def save(name, img):
    p = os.path.join(TMP, name + ".pfm"); ti.write_pfm(p, img.astype(np.float32)); return p


# ---------------------------------------------------------------------------
#  test pictures (scene linear DWG -> ARRI LogC3 / AWG3, like a camera file)
# ---------------------------------------------------------------------------
TO_AWG3 = np.linalg.inv(ti.AWG3_TO_DWG).T
def logc3(lin_dwg): return ti.logc3_encode(lin_dwg @ TO_AWG3).astype(np.float32)

CHART_LIN = ti.to_dwg(ti.scene())                       # 960 x 540 chart
CHART = save("chart", logc3(CHART_LIN))
CHART_DI = save("chart_di", ti.di_encode(CHART_LIN))
W, H = 480, 270
yy, xx = np.mgrid[0:H, 0:W]
disc_lin = np.full((H, W, 3), 0.05)
disc_lin[(xx - 240) ** 2 + (yy - 135) ** 2 < 6 ** 2] = 30.0      # one very bright light
DISC = save("disc", logc3(disc_lin))
flat_lin = np.full((H, W, 3), 0.18)
flat_lin[:, W // 2:] = 0.18 * 2 ** -3                             # right half: 3 stops under
FLAT = save("flat", logc3(flat_lin))
disc2_lin = np.full((H, W, 3), 0.05)
disc2_lin[(xx - 240) ** 2 + (yy - 135) ** 2 < 6 ** 2] = 4.0       # a moderately bright light (~4.5 stops)
DISC2 = save("disc2", logc3(disc2_lin))
FLAT_DI = save("flat_di", ti.di_encode(flat_lin))


def step(img, k):            # grey step k = 0..12  (-6 .. +6 stops) of the chart
    cx = int((k + 0.5) * 960 / 13)
    return img[505:516, cx - 8:cx + 8].reshape(-1, 3).mean(0)


def patch(img, i):           # colour checker patch i = 0..23
    r, k = divmod(i, 6)
    y, x = 30 + r * 68 + 31, 30 + k * 76 + 35
    return img[y - 12:y + 12, x - 12:x + 12].reshape(-1, 3).mean(0)


def chroma(c): return float(c.max() - c.min())
def luma(c): return float(0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2])
def ring(img, r0, r1, cx=240, cy=135):
    d2 = (xx - cx) ** 2 + (yy - cy) ** 2
    return img[(d2 >= r0 * r0) & (d2 < r1 * r1)].mean(0)
def far(img): return np.concatenate([img[:40, :40].reshape(-1, 3), img[-40:, -40:].reshape(-1, 3)])

# deterministic: no spatial effects; print = None (display curve) = the node-by-node PowerGrade output
CLEAN = dict(halOn=0, bloomOn=0, grainOn=0, print=0)
LEGACY = dict(stock=1, print=0, filmModel=1)                            # the v1.0 defaults (DV-250D, display curve)
NOFILM = dict(CLEAN, filmOn=0)
BLUE, GREEN, RED, SKIN = 12, 13, 14, 1

# =============================================================================
section("A  All-in-One == node-by-node PowerGrade (DCTL 01 -> 08)")
# =============================================================================
def chain(src, ins=None, wb=None, con=None, mix=None, sep=None, tone=None, film=None, out=None):
    a = dctl("01_DaviFilm_Input.dctl", src, **(ins or {}))
    a = dctl("02_DaviFilm_WhiteBalance.dctl", a, **(wb or {}))
    a = dctl("03_DaviFilm_Contrast.dctl", a, **(con or {}))
    a = dctl("04_DaviFilm_RGB_Mixer.dctl", a, **(mix or {}))
    a = dctl("05_DaviFilm_Color_Separation.dctl", a, **(sep or {}))
    a = dctl("06_DaviFilm_Tone.dctl", a, **(tone or {}))
    a = dctl("07_DaviFilm_FilmLook.dctl", a, **(film or {}))
    return ti.read_pfm(dctl("08_DaviFilm_Output.dctl", a, **(out or {})))

ref = chain(CHART, film=dict(uiGrainAmt=0, uiHalAmt=0))
e = np.abs(aio(CHART, grainOn=0, halOn=0, **LEGACY) - ref)
check(e.max() < 5e-3, f"default settings (no halation / grain): max err {e.max():.4f}, mean {e.mean():.5f}")
e = np.abs(aio(CHART, grainOn=0, **LEGACY) - chain(CHART, film=dict(uiGrainAmt=0)))
check(e.mean() < 2e-3, f"default settings with halation: mean err {e.mean():.5f}  (OFX gaussian blur vs DCTL 48-tap spiral)")
SET_D = dict(ins=dict(uiCamera=1, uiExposure=0.3), wb=dict(uiTemp=30, uiTint=-10, uiGainB=1.05),
             con=dict(uiContrast=1.3, uiShadows=0.4, uiHighlights=-0.3, uiSoftclip=0.3),
             mix=dict(uiRg=0.1, uiRr=0.9, uiOffB=0.01), sep=dict(uiYH=-5, uiYS=-0.2, uiGS=-0.4, uiBH=8, uiGsat=1.1),
             tone=dict(uiShAmt=0.5, uiHiAmt=0.4, uiFade=0.2, uiVib=0.2, uiDensity=0.3),
             film=dict(uiStock=2, uiStrength=0.8, uiHalAmt=0.8, uiBloomAmt=0.3, uiGrainAmt=0, uiWarmth=0.2),
             out=dict(uiCurve=3, uiContrast=1.1, uiSat=1.1))
SET_O = dict(exposure=0.3, temp=30, tint=-10, gainB=1.05, contrast=1.3, shadows=0.4, highlights=-0.3, rolloff=0.3,
             mixRG=0.1, mixRR=0.9, offB=0.01, sepYH=-5, sepYS=-0.2, sepGS=-0.4, sepBH=8, sepGlobalSat=1.1,
             shAmt=0.5, hiAmt=0.4, fade=0.2, vibrance=0.2, density=0.3, stock=2, strength=0.8, halAmount=0.8,
             bloomAmount=0.3, grainOn=0, warmth=0.2, curve=3, outContrast=1.1, outSat=1.1, print=0)
fx_off = dict(SET_D, film=dict(SET_D["film"], uiHalAmt=0, uiBloomAmt=0))
SET_O["filmModel"] = 1    # the DCTL node chain is the classic colour science
e = np.abs(aio(CHART, **dict(SET_O, halOn=0, bloomOn=0)) - chain(CHART, **fx_off))
check(e.max() < 6e-3, f"every section changed (no halation / bloom / grain): max err {e.max():.4f}, mean {e.mean():.5f}")
e = np.abs(aio(CHART, **SET_O) - chain(CHART, **SET_D))
check(e.mean() < 4e-3, f"every section changed, with halation + bloom: mean err {e.mean():.5f}")

# 01 Input -> 10 Film Print (physical film DCTL) == All-in-One physical colour science
fp_in = dctl("01_DaviFilm_Input.dctl", CHART)
for o_kw, d_kw in ((dict(), dict()),
                   (dict(stock=13, process=6, print=1, printProcess=1), dict(uiStock=13, uiProcess=6, uiPrint=1, uiPrintProc=1)),
                   (dict(stock=17, print=6, printerRed=4, printBlack=0.5), dict(uiStock=17, uiPrint=6, uiLightR=4, uiPrintBlack=0.5)),
                   (dict(stock=32, print=11), dict(uiStock=32, uiPrint=11)),
                   (dict(stock=24, print=10, filmContrast=1.2), dict(uiStock=24, uiPrint=10, uiFilmCon=1.2))):
    e = np.abs(aio(CHART, grainOn=0, halOn=0, bloomOn=0, **o_kw) - ti.read_pfm(dctl("10_DaviFilm_FilmPrint.dctl", fp_in, **d_kw)))
    check(e.max() < 1.2e-2 and e.mean() < 2e-3, f"Film Print DCTL == All-in-One physical film {o_kw}: max err {e.max():.4f}, mean {e.mean():.5f}")

# =============================================================================
section("B1 Input (camera log -> working space) + exposure")
# =============================================================================
base = aio(CHART, **NOFILM)
g = step(base, 6)
check(abs(g[1] - 0.42) < 0.015, f"LogC3: 18% grey -> {g[1]:.3f} on Rec.709 (target 0.42)")
check(all(chroma(step(base, k)) < 0.004 for k in range(13)), "LogC3: grey scale stays neutral")
check(all(step(base, k + 1)[1] > step(base, k)[1] for k in range(12)), "grey scale is monotonic")
di = aio(CHART_DI, camera=0, **NOFILM)
check(np.abs(di - base).mean() < 2e-3, f"DaVinci Intermediate input == LogC3 input of the same scene (mean diff {np.abs(di - base).mean():.5f})")
up = aio(CHART, exposure=1, **NOFILM)
check(all(abs(step(up, k)[1] - step(base, k + 1)[1]) < 0.01 for k in range(1, 11)), "Exposure +1 = one grey step brighter")
rec = save("rec709_in", base)
rt = aio(rec, camera=13, **NOFILM)
sel = (base.max(2) < 0.95) & (base.max(2) - base.min(2) < 0.12)
check(np.abs(rt - base)[sel].max() < 0.01, f"Rec.709 video input -> output round trip ({np.abs(rt - base)[sel].max():.4f})")
for cam in range(14):
    o = aio(CHART, camera=cam, **NOFILM)
    check(np.isfinite(o).all() and o.std() > 0.02, f"camera preset {cam}: renders")

# =============================================================================
section("B2 White balance")
# =============================================================================
w = step(aio(CHART, temp=40, **NOFILM), 6); check(w[0] > w[2] + 0.02, f"Temperature +40 warms grey (R {w[0]:.3f} > B {w[2]:.3f})")
w = step(aio(CHART, temp=-40, **NOFILM), 6); check(w[2] > w[0] + 0.02, f"Temperature -40 cools grey (B {w[2]:.3f} > R {w[0]:.3f})")
w = step(aio(CHART, tint=40, **NOFILM), 6); check(w[1] < (w[0] + w[2]) / 2 - 0.005, "Tint +40 = magenta")
w = step(aio(CHART, tint=-40, **NOFILM), 6); check(w[1] > (w[0] + w[2]) / 2 + 0.005, "Tint -40 = green")
w = step(aio(CHART, gainR=1.2, **NOFILM), 6); check(w[0] > g[0] + 0.02, "Red Gain raises red")
w = aio(CHART, temp=40, wbOn=0, **NOFILM); check(np.abs(w - base).max() < 1e-5, "Enable White Balance = off -> no effect")

# =============================================================================
section("B3 Contrast")
# =============================================================================
c = aio(CHART, contrast=1.5, **NOFILM)
check(step(c, 9)[1] > step(base, 9)[1] + 0.02 and step(c, 3)[1] < step(base, 3)[1] - 0.01, "Contrast 1.5: brights up, darks down")
check(abs(step(c, 6)[1] - g[1]) < 0.01, "Contrast pivots on 18% grey")
c = aio(CHART, shadows=1, **NOFILM); check(step(c, 3)[1] > step(base, 3)[1] + 0.02 and abs(step(c, 10)[1] - step(base, 10)[1]) < 0.02, "Shadows +1 lifts shadows only")
c = aio(CHART, highlights=-1, **NOFILM); check(step(c, 10)[1] < step(base, 10)[1] - 0.02 and abs(step(c, 2)[1] - step(base, 2)[1]) < 0.01, "Highlights -1 lowers highlights only")
c = aio(CHART, blackPoint=1, **NOFILM); check(step(c, 1)[1] > step(base, 1)[1] + 0.01, "Black Point +1 lifts black")
c, c0 = aio(CHART, rolloff=1, outOn=0, **NOFILM), aio(CHART, outOn=0, **NOFILM)
check(step(c, 12)[1] < step(c0, 12)[1] - 0.01 and abs(step(c, 4)[1] - step(c0, 4)[1]) < 1e-3, "Highlight Rolloff compresses the top (log), shadows untouched")
c1 = aio(CHART, contrast=1.5, **NOFILM); c2 = aio(CHART, contrast=1.5, contrastMode=1, **NOFILM)
check(chroma(patch(c2, RED)) < chroma(patch(c1, RED)), "Contrast Mode 'Luminance Only' adds less saturation than 'Per Channel'")

# =============================================================================
section("B4 RGB mixer (channel separation)")
# =============================================================================
m = aio(CHART, mono=1, **NOFILM); check((m.max(2) - m.min(2)).max() < 3e-3, "Monochrome -> R = G = B everywhere")
m = aio(CHART, mixRG=0.5, mixPreserve=0, **NOFILM); check(patch(m, GREEN)[0] > patch(base, GREEN)[0] + 0.03, "Red from Green 0.5 -> green patch gets red")
m = aio(CHART, mixRG=0.5, **NOFILM); check(chroma(step(m, 6)) < 0.005, "Preserve Brightness keeps greys neutral")
m = aio(CHART, offR=0.05, **NOFILM); w = step(m, 6); check(w[0] > w[1] + 0.02, "Red Offset +0.05 -> red cast")
m = aio(CHART, conR=1.3, **NOFILM)
check(step(m, 10)[0] - step(m, 10)[1] > 0.01 and step(m, 3)[0] < step(m, 3)[1], "Red Contrast 1.3 -> red stretched around grey")

# =============================================================================
section("B5 Color separation (6 vectors)")
# =============================================================================
s = aio(CHART, sepRS=-1, **NOFILM)
check(chroma(patch(s, RED)) < 0.5 * chroma(patch(base, RED)), f"Red Sat -1 desaturates red ({chroma(patch(base, RED)):.2f} -> {chroma(patch(s, RED)):.2f})")
check(abs(chroma(patch(s, BLUE)) - chroma(patch(base, BLUE))) < 0.05, "... and leaves blue alone")
s = aio(CHART, sepGH=25, **NOFILM)
def hue(c): return np.degrees(np.arctan2(0.866 * (c[1] - c[2]), c[0] - 0.5 * (c[1] + c[2])))
check(abs(hue(patch(s, GREEN)) - hue(patch(base, GREEN))) > 5, "Green Hue +25 rotates green")
s = aio(CHART, sepYL=1, **NOFILM)
check(luma(patch(s, SKIN)) > luma(patch(base, SKIN)) + 0.01, "Yellow Skin Lum +1 brightens skin")
s = aio(CHART, sepGlobalSat=0, **NOFILM)
check(max(chroma(patch(s, i)) for i in range(18)) < 0.03, "Global Saturation 0 -> near black & white")

# =============================================================================
section("B6 Tone (split toning, fade, saturation)")
# =============================================================================
t = aio(CHART, shAmt=1, **NOFILM); w = step(t, 3); check(w[2] > w[0] + 0.01 and w[1] > w[0], "Shadow tint (hue 190) -> teal shadows")
t = aio(CHART, hiAmt=1, **NOFILM); w = step(t, 9); check(w[0] > w[2] + 0.01, "Highlight tint (hue 35) -> amber highlights")
t = aio(CHART, midAmt=1, midHue=120, **NOFILM); w = step(t, 6); check(w[1] > w[0] and w[1] > w[2], "Midtone tint (hue 120) -> green mids")
t = aio(CHART, fade=1, **NOFILM); check(step(t, 0)[1] > step(base, 0)[1] + 0.02, "Fade lifts the blacks")
t = aio(CHART, toneSat=0, **NOFILM); check(max(chroma(patch(t, i)) for i in range(18)) < 0.02, "Saturation 0 -> black & white")
t = aio(CHART, vibrance=1, **NOFILM)
low, hi_ = 2, RED   # blue sky (soft colour) vs red (strong colour)
check(chroma(patch(t, low)) / chroma(patch(base, low)) > chroma(patch(t, hi_)) / chroma(patch(base, hi_)), "Vibrance boosts soft colours more than strong ones")
t = aio(CHART, density=1, **NOFILM); check(luma(patch(t, RED)) < luma(patch(base, RED)) - 0.01 and chroma(step(t, 6)) < 0.004, "Color Density darkens strong colours, greys unchanged")

# =============================================================================
section("B7 Film stock")
# =============================================================================
neutral = aio(CHART, stock=0, **CLEAN)
names = ["Clean Neutral", "DV-250D", "DV-500T", "DV-400 Portrait", "DV-200 Golden", "DV-100 Slide", "DV-800 Night", "Bleach Bypass", "Cross Process", "DV-400 Mono"]
for k in range(1, 10):
    f = aio(CHART, stock=k, **CLEAN)
    check(np.isfinite(f).all() and np.abs(f - neutral).mean() > 0.004, f"stock {names[k]}: renders and has its own look (diff {np.abs(f - neutral).mean():.3f})")
f = aio(CHART, stock=9, **CLEAN); check((f.max(2) - f.min(2)).max() < 3e-3, "DV-400 Mono BW is black & white")
f0 = aio(CHART, strength=0, **CLEAN); check(np.abs(f0 - base).mean() < 2e-3, "Look Strength 0 == film off")
f = aio(CHART, filmExposure=1, **CLEAN); check(step(f, 6)[1] > step(aio(CHART, **CLEAN), 6)[1] + 0.05, "Film Exposure +1 brightens")
fl = aio(CHART, **CLEAN)
f = aio(CHART, filmContrast=1.4, **CLEAN); check(step(f, 10)[1] - step(f, 2)[1] > step(fl, 10)[1] - step(fl, 2)[1] + 0.02, "Film Contrast 1.4 widens the tonal range")
f = aio(CHART, filmSat=0, **CLEAN); check(chroma(patch(f, RED)) < 0.5 * chroma(patch(fl, RED)), "Film Saturation 0 desaturates")
f = aio(CHART, warmth=1, **CLEAN); w, w0 = step(f, 6), step(fl, 6); check(w[0] - w[2] > w0[0] - w0[2] + 0.02, "Negative Warmth +1 warms")

# =============================================================================
section("B8 Halation  (one bright light on a dark background)")
# =============================================================================
H0 = aio(DISC, **NOFILM)
HAL = dict(halOn=1, halAmount=1.0, halRadius=3, filmOn=0, grainOn=0, bloomOn=0, print=0)
H1 = aio(DISC, **HAL)
d = ring(H1, 8, 20) - ring(H0, 8, 20)
check(d[0] > 0.02 and d[0] > 1.5 * d[2], f"glow around the light, red-orange (dR {d[0]:.3f} dG {d[1]:.3f} dB {d[2]:.3f})")
check(np.abs(far(H1) - far(H0)).max() < 1e-4, "no change far from the light")
H3 = aio(DISC, **dict(HAL, halRadius=5))
check((ring(H3, 25, 40) - ring(H0, 25, 40))[0] > (ring(H1, 25, 40) - ring(H0, 25, 40))[0] + 0.003, "bigger Radius spreads the glow further")
L0, L2, L4 = aio(DISC2, **NOFILM), aio(DISC2, **HAL), aio(DISC2, **dict(HAL, halThreshold=4))
check((ring(L4, 8, 20) - ring(L0, 8, 20))[0] < 0.8 * (ring(L2, 8, 20) - ring(L0, 8, 20))[0], "higher Threshold -> less halation")
Hh = aio(DISC, **dict(HAL, halHue=45))
dh = ring(Hh, 8, 20) - ring(H0, 8, 20)
check(dh[1] / dh[0] > d[1] / d[0] + 0.05, "Halation Hue 45 -> more orange / yellow")
Hs = aio(DISC, **dict(HAL, halSat=0))
ds = ring(Hs, 8, 20) - ring(H0, 8, 20)
check(ds[2] / ds[0] > 0.8, "Halation Saturation 0 -> neutral glow")
check(np.abs(aio(DISC, halAmount=1.0, halOn=0, filmOn=0, grainOn=0, print=0) - H0).max() < 1e-6, "Enable Halation off -> no glow")

# =============================================================================
section("B9 Bloom")
# =============================================================================
B1 = aio(DISC, bloomAmount=1.0, halOn=0, filmOn=0, grainOn=0, print=0)
db = ring(B1, 12, 40) - ring(H0, 12, 40)
check(db.min() > 0.01 and db[2] / db[0] > 0.7, f"soft neutral glow (dR {db[0]:.3f} dB {db[2]:.3f})")
check(np.abs(far(B1) - far(H0)).max() < 1e-4, "no change far from the light")
B2 = aio(DISC, bloomAmount=1.0, bloomRadius=8, halOn=0, filmOn=0, grainOn=0, print=0)
check((ring(B2, 60, 90) - ring(H0, 60, 90)).mean() > (ring(B1, 60, 90) - ring(H0, 60, 90)).mean(), "bigger Bloom Radius reaches further")

# =============================================================================
section("B10 Grain")
# =============================================================================
G0 = aio(FLAT, **NOFILM)
check(G0[20:-20, 20:220].std(axis=(0, 1)).max() < 1e-4, "grain off -> flat stays flat")
G1 = aio(FLAT, grainAmount=0.5, halOn=0, filmOn=0)
sd = G1[20:-20, 20:220].std(axis=(0, 1))
check(sd.min() > 0.004, f"grain visible on 18% grey (std {sd.mean():.4f})")
# same strength as the DCTL grain: compare the 'Grain Only' views of the FilmLook node (DI)
dg = ti.read_pfm(dctl("07_DaviFilm_FilmLook.dctl", FLAT_DI, uiView=4, uiStock=0, uiHalAmt=0, uiGrainAmt=0.5))
og = ofx("com.davifilm.07_DaviFilm_FilmLook", FLAT_DI, uiView=4, uiStock=0, uiHalAmt=0, uiGrainAmt=0.5)
r = og[20:-20, 20:220].std() / dg[20:-20, 20:220].std()
check(0.85 < r < 1.15, f"grain strength matches the DCTL (std ratio {r:.3f})")
def corr(a, lag):
    a = a - a.mean(); return float((a[:, :-lag] * a[:, lag:]).mean() / (a * a).mean())
ca, cb = corr(og[20:-20, 20:220, 1], 1), corr(dg[20:-20, 20:220, 1], 1)
check(abs(ca - cb) < 0.12, f"grain size matches the DCTL (neighbour correlation {ca:.2f} vs {cb:.2f})")
# film format decides the grain size: on a UHD-wide frame 16mm grain is coarser than 35mm
FLATW = save("flat_wide", ti.di_encode(np.full((120, 3840, 3), 0.18)))
GW = {fm: aio(FLATW, camera=0, filmFormat=fm, grainAmount=0.5, halOn=0, grainAnimate=0, **dict(LEGACY, stock=13)) for fm in range(7)}
check(corr(GW[1][20:-20, 100:-100, 1], 2) > corr(GW[3][20:-20, 100:-100, 1], 2) + 0.15,
      f"Film Format 16mm -> coarser grain than 35mm (corr {corr(GW[1][20:-20, 100:-100, 1], 2):.2f} vs {corr(GW[3][20:-20, 100:-100, 1], 2):.2f})")
Gm = aio(FLAT, grainAmount=0.5, grainColor=0, halOn=0, filmOn=0)[20:-20, 20:220].reshape(-1, 3)
Gc = aio(FLAT, grainAmount=0.5, grainColor=1, halOn=0, filmOn=0)[20:-20, 20:220].reshape(-1, 3)
check(np.corrcoef(Gm[:, 0], Gm[:, 2])[0, 1] > 0.98, "Grain Color 0 -> monochrome grain")
check(abs(np.corrcoef(Gc[:, 0], Gc[:, 2])[0, 1]) < 0.3, "Grain Color 1 -> independent colour grain")
Gf1 = aio(FLAT, frame=1, grainAmount=0.5, halOn=0, filmOn=0)
check(np.abs(Gf1 - G1).mean() > 1e-3, "Animate Grain: new pattern on the next frame")
Ga0 = aio(FLAT, grainAmount=0.5, grainAnimate=0, halOn=0, filmOn=0)
Ga1 = aio(FLAT, frame=1, grainAmount=0.5, grainAnimate=0, halOn=0, filmOn=0)
check(np.abs(Ga1 - Ga0).max() < 1e-7, "Animate Grain off: frozen pattern")
check(np.abs(aio(FLAT, grainAmount=0.5, grainSeed=77, halOn=0, filmOn=0) - G1).mean() > 1e-3, "Grain Seed changes the pattern")
def dark_vs_mid(img): return img[20:-20, 260:460].std() / img[20:-20, 20:220].std()
gp = aio(FLAT, grainAmount=0.5, grainShadow=1, halOn=0, filmOn=0); gn = aio(FLAT, grainAmount=0.5, grainShadow=-1, halOn=0, filmOn=0)
check(dark_vs_mid(gp) > dark_vs_mid(gn), "Grain Shadow Bias +1 puts more grain in the shadows")

# =============================================================================
section("B12 Film library: negatives, development, print, film format, presets, node roles")
# =============================================================================
STOCK_N, PRINT_N, PROC_N = 74, 12, 10
BW_STOCKS = {9, 15, 24, 25, 34, 44, 45, 46, 47, 48, 49, 50, 60, 64, 65, 66, 67, 68, 69, 70, 71, 72, 73}
neg = {k: aio(CHART, stock=k, **CLEAN) for k in range(STOCK_N)}
ok_finite = all(np.isfinite(v).all() and v.min() >= 0 and v.max() <= 1 for v in neg.values())
check(ok_finite, f"all {STOCK_N} negative stocks render valid display values")
bw_ok = all((neg[k].max(2) - neg[k].min(2)).max() < 3e-3 for k in BW_STOCKS)
check(bw_ok, f"the {len(BW_STOCKS)} black & white stocks are neutral (R = G = B)")
colour_ok = all(chroma(patch(neg[k], RED)) > 0.1 for k in range(STOCK_N) if k not in BW_STOCKS)
check(colour_ok, "every colour stock keeps colour")
same = [(a, b) for a in range(STOCK_N) for b in range(a + 1, STOCK_N)
        if a not in BW_STOCKS and b not in BW_STOCKS and np.abs(neg[a] - neg[b]).mean() < 0.002]
check(not same, f"every colour stock has its own look (identical pairs: {same[:5]})")
def rel_con(img): return step(img, 10)[1] - step(img, 2)[1]
check(chroma(patch(neg[32], RED)) > chroma(patch(neg[17], RED)) + 0.05, "Velvia 50 is more saturated than Portra 400")
w500, w50 = step(neg[13], 2), step(neg[10], 2)
check(w500[2] - w500[0] > w50[2] - w50[0], "Vision3 500T has cooler (teal) shadows than 50D")
lp = patch(neg[41], GREEN)
check(lp[0] > lp[1] and lp[2] > lp[1], f"LomoChrome Purple turns green to purple ({lp.round(2)})")
tq = patch(neg[43], SKIN)
check(tq[2] > tq[0], f"LomoChrome Turquoise turns skin / orange to blue ({tq.round(2)})")

# development
c = {p: rel_con(aio(CHART, stock=13, process=p, **CLEAN)) for p in range(PROC_N)}
check(c[0] < c[1] < c[2] < c[3], f"Push +1/+2/+3 -> more contrast ({c[0]:.3f} < {c[1]:.3f} < {c[2]:.3f} < {c[3]:.3f})")
check(c[5] < c[4] < c[0], f"Pull -1/-2 -> less contrast ({c[5]:.3f} < {c[4]:.3f} < {c[0]:.3f})")
bb = aio(CHART, stock=13, process=6, **CLEAN); n0 = aio(CHART, stock=13, **CLEAN)
check(chroma(patch(bb, RED)) < 0.75 * chroma(patch(n0, RED)) and rel_con(bb) > rel_con(n0), "Bleach Bypass -> desaturated + harder")
enr = aio(CHART, stock=13, process=7, **CLEAN)
check(chroma(patch(bb, RED)) < chroma(patch(enr, RED)) < chroma(patch(n0, RED)), "Silver Retention sits between normal and bleach bypass")
xp = aio(CHART, stock=23, process=8, **CLEAN)
check(np.abs(xp - aio(CHART, stock=23, **CLEAN)).mean() > 0.02, "Cross Process shifts the colours")
fl = aio(CHART, stock=13, process=9, **CLEAN)
check(step(fl, 1)[1] > step(n0, 1)[1] + 0.01 and abs(step(fl, 10)[1] - step(n0, 10)[1]) < 0.02, "Flashed Negative lifts the shadows only")
check(np.abs(aio(CHART, stock=13, process=2, processAmount=0, **CLEAN) - n0).max() < 2e-3, "Development Strength 0 == normal")
FL = dict(camera=0, halOn=0, grainAnimate=0, grainAmount=0.5, print=0)
g_n = aio(FLATW, stock=13, **FL)[20:-20, 100:-100].std()
g_p = aio(FLATW, stock=13, process=2, **FL)[20:-20, 100:-100].std()
check(g_p > 1.2 * g_n, f"Push +2 -> more grain (std {g_p:.4f} vs {g_n:.4f})")
gs = [aio(FLATW, stock=k, **FL)[20:-20, 100:-100].std() for k in (10, 13, 48)]
check(gs[0] < gs[1] < gs[2], f"stock grain: 50D < 500T < Delta 3200 ({gs[0]:.4f} < {gs[1]:.4f} < {gs[2]:.4f})")

# print
P0 = aio(CHART, stock=13, **CLEAN)
prints = {p: aio(CHART, stock=13, **dict(CLEAN, print=p)) for p in range(PRINT_N)}
check(all(np.isfinite(v).all() and v.min() >= 0 and v.max() <= 1 for v in prints.values()), f"all {PRINT_N} print stocks render valid display values")
check(all(np.abs(prints[p] - P0).mean() > 0.003 for p in range(1, PRINT_N)), "every print stock changes the picture")
check(all((prints[p].max(2) - prints[p].min(2)).max() < 3e-3 for p in (5, 10)), "B&W prints (2302, Multigrade) give a neutral B&W picture")
check(rel_con(prints[2]) > rel_con(prints[1]) > rel_con(prints[3]), "2393 is harder than 2383, 3513 softer")
PR = dict(CLEAN, stock=13, print=1)
pb = prints[1]
def stepp(img): return step(img, 6)
v = aio(CHART, printExposure=1, **PR); check(stepp(v)[1] > stepp(pb)[1] + 0.05, "Print Exposure +1 brightens")
for ch, nm in ((0, "printerRed"), (1, "printerGreen"), (2, "printerBlue")):
    v = stepp(aio(CHART, **dict(PR, **{nm: 12}))); b0 = stepp(pb)
    others = [k for k in range(3) if k != ch]
    check(v[ch] - v[others].mean() > b0[ch] - b0[others].mean() + 0.02, f"{nm} +12 points -> more {'RGB'[ch]}")
v = aio(CHART, printContrast=1.4, **PR); check(rel_con(v) > rel_con(pb) + 0.03, "Print Contrast 1.4 widens the range")
v = aio(CHART, printBlack=1, **PR); check(step(v, 1)[1] < step(pb, 1)[1] - 0.005, "Print Black Density +1 -> deeper blacks")
v = aio(CHART, printBlack=-1, **PR); check(step(v, 1)[1] > step(pb, 1)[1] + 0.005, "Print Black Density -1 -> lifted blacks")
v = aio(CHART, printRolloff=2, **PR); check(step(v, 11)[1] < step(pb, 11)[1] - 0.01, "Print Highlight Rolloff +2 -> softer highlights")
v = aio(CHART, printSat=0, **PR); check(max(chroma(patch(v, i)) for i in range(18)) < 0.01, "Print Saturation 0 -> black & white")
v = aio(CHART, printFlash=1, **PR); check(step(v, 9)[1] < step(pb, 9)[1] - 0.01, "Print Flash greys the highlights (pre-exposed print stock)")
v = aio(CHART, printProcess=1, **PR); check(step(v, 2)[1] < step(pb, 2)[1] - 0.005 and chroma(patch(v, RED)) < chroma(patch(pb, RED)), "Print bleach bypass -> deeper shadows, less colour")
v2 = aio(CHART, printProcess=2, **PR); check(step(v, 2)[1] < step(v2, 2)[1] <= step(pb, 2)[1] + 1e-4, "Print ENR sits between normal and bleach bypass")
v = aio(CHART, filmModel=1, **PR); check(np.abs(v - pb).mean() > 0.005 and np.isfinite(v).all(), "Color Science Classic renders the v1.2 look")
v = aio(CHART, printStrength=0, **PR); check(np.abs(v - aio(CHART, **dict(PR, print=0))).max() < 3e-3, "Print Strength 0 == no print (display curve)")
v = stepp(aio(CHART, toning=1, toningAmount=1, stock=24, **dict(CLEAN, print=10)))
check(v[0] > v[2] + 0.03, "Sepia toning warms a B&W print")
v = aio(CHART, toning=4, toningAmount=1, stock=24, **dict(CLEAN, print=10)); check(stepp(v)[2] > stepp(v)[0] + 0.03, "Cyanotype toning -> blue")

# film format
sd = [GW[fm][20:-20, 100:-100].std() for fm in range(7)]
check(all(sd[i] > sd[i + 1] for i in range(6)), "grain strength: Super 8 > 16mm > Super 16 > 35mm > 35mm stills > 65mm > IMAX  (" + " > ".join(f"{x:.4f}" for x in sd) + ")")
H16 = aio(DISC, **dict(HAL, filmFormat=1)); H65 = aio(DISC, **dict(HAL, filmFormat=5))
check((ring(H16, 25, 40) - ring(H0, 25, 40))[0] > (ring(H65, 25, 40) - ring(H0, 25, 40))[0] + 0.002, "halation spreads further on 16mm than on 65mm")
Hcs = aio(DISC, **dict(HAL, filmOn=1, stock=35, print=0)); Hv3 = aio(DISC, **dict(HAL, filmOn=1, stock=13, print=0))
check((ring(Hcs, 8, 20) - ring(H0, 8, 20))[0] > 1.3 * (ring(Hv3, 8, 20) - ring(H0, 8, 20))[0], "CineStill 800T (no anti-halation layer) glows much more than Vision3 500T")

# look presets: picking one in the menu fills in the settings
def edits(src, edit, **kw):
    out = os.path.join(TMP, "e_" + hashlib.md5(repr((src, sorted(edit.items()), sorted(kw.items()))).encode()).hexdigest() + ".pfm")
    r = subprocess.run([HOST, "render", AIO, src, out, "0"] + [f"!{k}={v}" for k, v in edit.items()] + [f"{k}={v}" for k, v in kw.items()],
                       capture_output=True, text=True, env=dict(os.environ, DF_DUMP_PARAMS="1"))
    if r.returncode: raise RuntimeError(f"exit {r.returncode} {r.stderr.strip()}")
    vals = {l.split()[1]: float(l.split()[2]) for l in r.stdout.splitlines() if l.startswith("PARAM ")}
    return ti.read_pfm(out).astype(np.float64), vals
code = open(os.path.join(HERE, "..", "ofx", "src", "DaviFilmAllInOne.cpp")).read()
table = re.findall(r'^\s*\{"([^"]+)", (\d+), (\d+), (\d+), (\d+), ([\d.]+), ([\d.]+), ([\d.]+), (\d+), ([\d.]+)(?:,\s*"([^"]*)")?\},', code, re.M)
check(len(table) >= 80, f"{len(table) - 1} look presets defined")
bad, looks = [], []
for i, row in enumerate(table):
    if i == 0: continue
    img, vals = edits(CHART, {"lookPreset": i})
    want = dict(stock=int(row[1]), process=int(row[2]), print=int(row[3]), filmFormat=int(row[4]), grainAmount=float(row[5]),
                halAmount=float(row[6]), bloomAmount=float(row[7]), toning=int(row[8]), filmOn=1, outOn=1, grainOn=1)
    want.update({k: float(x) for k, x in re.findall(r"(\w+)=(-?[\d.]+)", row[10])})     # the creative grade
    if not row[10]: want.update(shAmt=0, hiAmt=0, fade=0, toneSat=1)                    # film-only preset: neutral grade
    wrong = [k for k, v in want.items() if abs(vals.get(k, -99) - v) > 1e-6]
    if wrong or not np.isfinite(img).all() or img.min() < 0 or img.max() > 1: bad.append((row[0], wrong))
    looks.append(img)
check(not bad, f"every look preset sets its negative / process / print / format / grain / halation / creative grade and renders ({bad[:3]})")
dup = [(i + 1, j + 1) for i in range(len(looks)) for j in range(i) if np.abs(looks[i] - looks[j]).mean() < 0.003]
check(not dup, f"every look preset looks different ({dup[:4]})")
img, vals = edits(CHART, {"lookPreset": 0}, stock=5, print=3)
check(vals["stock"] == 5 and vals["print"] == 3, "Look Preset 'Custom' keeps the user's settings")

# node roles (PowerGrade): node 1 = input + balance -> log, node 2 = film + print + output from log
GRADE = dict(exposure=0.3, temp=20, contrast=1.2, sepGlobalSat=1.1, shAmt=0.3)
n1, v1 = edits(CHART, {"nodeRole": 1}, **GRADE)
check(all(v1[k] == 0 for k in ("filmOn", "halOn", "bloomOn", "grainOn", "outOn")) and all(v1[k] == 1 for k in ("wbOn", "conOn", "mixOn", "sepOn", "toneOn")),
      "Node Role 1 turns on the grade sections and off the film / print / output")
n1p = save("node1", n1.astype(np.float32))
n2, v2 = edits(n1p, {"nodeRole": 2}, **dict(GRADE, stock=13))
check(v2["camera"] == 0 and all(v2[k] == 0 for k in ("wbOn", "conOn", "mixOn", "sepOn", "toneOn")), "Node Role 2 reads DaVinci Intermediate and skips the grade sections")
# compare without the spatial effects: role 2 turns them on, so switch them off after the role (plain overrides win)
n2c = aio(n1p, camera=0, exposure=0, wbOn=0, conOn=0, mixOn=0, sepOn=0, toneOn=0, stock=13, print=1, halOn=0, bloomOn=0, grainOn=0)
one = aio(CHART, stock=13, print=1, halOn=0, bloomOn=0, grainOn=0, **GRADE)
e = np.abs(n2c - one)
check(e.max() < 6e-3, f"Node 1 -> Node 2 == everything in one node (max err {e.max():.4f})")

# black & white stays neutral everywhere (greyscale fix)
for nm, kw in (("Monochrome + colour stock + print + colour grain + halation", dict(mono=1, stock=17, print=1, grainColor=1, halAmount=1)),
               ("B&W stock + colour grain + Warm display curve", dict(stock=24, print=0, curve=3, grainColor=1)),
               ("colour stock printed on B&W paper + colour grain", dict(stock=17, print=10, grainColor=1)),
               ("B&W stock pushed +2 on 2383", dict(stock=46, process=2, print=1, grainColor=1))):
    m = aio(CHART, **kw)
    check((m.max(2) - m.min(2)).max() < 3e-3, f"B&W neutral: {nm}")

# =============================================================================
section("B11 Output (log -> display)")
# =============================================================================
s709, ssrgb = step(base, 6), step(aio(CHART, display=1, **NOFILM), 6)
check(abs(s709[1] - ssrgb[1]) > 0.005, "Display sRGB differs from Rec.709 gamma 2.4")
for k in range(6):
    o = aio(CHART, curve=k, **NOFILM)
    check(np.isfinite(o).all() and 0.0 <= o.min() and o.max() <= 1.0, f"Tone Curve {k}: valid display values")
check(abs(step(aio(CHART, midGrey=50, **NOFILM), 6)[1] - 0.50) < 0.015, "Mid Grey Level 50 -> 18% grey at 50%")
o = aio(CHART, outOn=0, **NOFILM)
check(abs(step(o, 6)[1] - 0.336) < 0.004, f"Output off -> DaVinci Intermediate log (18% grey = {step(o, 6)[1]:.3f})")
o = aio(CHART, gamutCompress=0, **NOFILM); check(np.isfinite(o).all(), "Gamut Compress 0 renders")

# =============================================================================
section("C  View / Inspector modes")
# =============================================================================
final = aio(CHART)
sp = aio(CHART, view=1)
left = aio(CHART, **CLEAN, filmOn=0)
check(np.abs(sp[:, :470] - left[:, :470]).max() < 1e-5, "Split: left = grade without film / halation / grain")
check(np.abs(sp[:, 490:] - final[:, 490:]).max() < 1e-6, "Split: right = final")
check(np.abs(sp[:, 480] - 0.75).max() < 1e-6, "Split: divider line")
v = aio(DISC, view=2, filmOn=0, halAmount=1.0, halRadius=3, print=0)
check(far(v).max() < 0.01 and ring(v, 8, 20)[0] > 0.05, "Halation Only: just the glow")
v = aio(DISC, view=3, filmOn=0, bloomAmount=1.0, print=0)
check(far(v).max() < 0.01 and ring(v, 12, 30).min() > 0.05, "Bloom Only: just the bloom")
v = aio(FLAT, view=4, grainAmount=0.5)
check(abs(v[20:-20, 20:220, 1].mean() - 0.42) < 0.03 and v[20:-20, 20:220].std() > 0.005, "Grain Only: grain on mid grey")
v = aio(CHART, view=5)
top = [v[60:200, int(x * 960) - 30:int(x * 960) + 30].mean() for x in (1 / 6, 0.5, 5 / 6)]
check(top[0] < top[1] < top[2] and v[60:200].std() > 0.05, "Grain Test Card: -3 / 0 / +3 stop patches + ramp")
check(v[60:200, 400:560].std() > 0.004, "Grain Test Card: shows grain")
v = aio(DISC, view=6, filmOn=0, halAmount=1.0, halRadius=3, grainOn=0)
check(np.abs(far(v)[:, 1] - 0.42).max() < 0.02 and ring(v, 8, 20)[0] - 0.42 > 0.03, "Difference: grey where nothing changes, bright where halation adds light")
v = aio(DISC, view=7, filmOn=0, print=0)
check(v[135, 240].max() > 0.3 and far(v).max() < 0.01, "Halation Mask: the lights that make halation")
v = aio(CHART, view=8); check(np.abs(v - aio(CHART, halOn=0, bloomOn=0, grainOn=0)).max() < 1e-5, "Look Without Halation-Bloom-Grain")
v = aio(CHART, view=9, **NOFILM)
check(np.abs(step(v, 6) - [0.2, 0.8, 0.2]).max() < 0.01, f"False Color IRE: 18% grey = green ({step(v, 6).round(2)})")
check(np.abs(v[350, 850] - [1, 0, 0]).max() < 0.01, "False Color IRE: clipped window = red")
check(np.abs(v[530, 5] - [0.45, 0, 0.6]).max() < 0.02, "False Color IRE: legend strip at the bottom")
v = aio(CHART, view=10, **NOFILM)
fc = {-5: [0.20, 0.0, 0.65], -4: [0.0, 0.20, 0.85], -3: [0.0, 0.55, 1.0], -2: [0.0, 0.75, 0.75], -1: [0.35, 0.62, 0.38],
      0: [0.15, 0.88, 0.15], 1: [1.0, 0.60, 0.75], 2: [0.95, 0.92, 0.55], 3: [1.0, 0.80, 0.0], 4: [1.0, 0.45, 0.0], 5: [1.0, 0.0, 0.0]}
okfc = all(np.abs(step(v, k + 6) - fc[k]).max() < 0.01 for k in range(-5, 6))
check(okfc, "False Color Stops: every grey step shows the colour of its stop (-5 .. +5)")
v = aio(CHART, view=11)
check((v.max(2) - v.min(2)).max() < 1e-6 and np.abs(v[..., 0] - (final @ [0.2126, 0.7152, 0.0722]))[:500].max() < 2e-3, "Greyscale Luma = luma of the final picture")
v = aio(CHART, view=12)[:500]
check(np.abs(v * 10 - np.round(v * 10)).max() < 1e-4, "Greyscale Zones: 10% steps")
v = aio(CHART, view=13, **NOFILM)
win = v[300:400, 800:900].reshape(-1, 3)
check((np.abs(win - [1, 0.15, 0.15]).max(1) < 1e-3).mean() > 0.3, "Zebra: red stripes on the clipped window")
check((np.abs(v[505:516, 5:70].reshape(-1, 3) - [0.15, 0.35, 1]).max(1) < 1e-3).mean() > 0.2, "Zebra: blue stripes in crushed blacks")
v = aio(CHART, view=14, **NOFILM); check(np.abs(v[350, 850] - 1).max() < 1e-6, "Clipping Check: clipped window = white")
for k, ch in ((15, 0), (16, 1), (17, 2)):
    v = aio(CHART, view=k)
    check(np.abs(v[..., 0] - final[..., ch])[:500].max() < 1e-6 and (v.max(2) - v.min(2)).max() < 1e-6, f"{'RGB'[ch]} Channel view = that channel")
v = aio(CHART, view=18, **NOFILM)
check(np.abs(step(v, 6) - [0.05, 0.05, 0.25]).max() < 0.02 and patch(v, RED)[0] > 0.5, "Saturation Map: greys cold, red hot")

# =============================================================================
section("D  Separate nodes, Grain / Halation, RapidGrade")
# =============================================================================
ids = [l.split()[0] for l in subprocess.run([HOST, "list"], capture_output=True, text=True, check=True).stdout.splitlines()]
check(len(ids) == 16 and {AIO, "com.davifilm.Color", "com.davifilm.Texture"} <= set(ids), f"{len(ids)} plug-ins registered (All-in-One, Color, Texture, RapidGrade + 12 PowerGrade nodes)")
rg = ofx("com.davifilm.DaviFilm_RapidGrade", CHART, uiGrainAmt=0)
rd = ti.read_pfm(dctl("DaviFilm_RapidGrade.dctl", CHART, uiGrainAmt=0))
check(np.abs(rg - rd).mean() < 2e-3, f"RapidGrade == its DCTL (mean err {np.abs(rg - rd).mean():.5f})")
for v in range(8):
    o = ofx("com.davifilm.DaviFilm_RapidGrade", CHART, uiView=v)
    check(np.isfinite(o).all() and o.std() > 0.01, f"RapidGrade view {v} renders")
hal = ofx("com.davifilm.DaviFilm_Halation", dctl("01_DaviFilm_Input.dctl", DISC))
hd = ti.read_pfm(dctl("DaviFilm_Halation.dctl", dctl("01_DaviFilm_Input.dctl", DISC)))
check(np.abs(hal - hd).mean() < 2e-3, "Halation node == its DCTL")
gr = ofx("com.davifilm.DaviFilm_Grain", FLAT_DI)
check(0.85 < gr[20:-20, 20:220].std() / ti.read_pfm(dctl("DaviFilm_Grain.dctl", FLAT_DI))[20:-20, 20:220].std() < 1.15, "Grain node: same grain strength as its DCTL")

# footage with NaN / Inf / absurd values (RAW, other effects, full-res media) must never crash
bad = np.random.default_rng(2).uniform(0.05, 0.9, (90, 160, 3)).astype(np.float32)
bad[5:15, :, 0] = np.nan; bad[20:30, :, 1] = np.inf; bad[35:45, :, 2] = -np.inf
bad[50:60] = 1e30; bad[65:75] = -1e30; bad[:, 100:110] = np.nan
pb = save("nan_inf", bad)
for pid in ids:
    views = range(20) if pid == AIO else [0]
    ok, why = True, ""
    for view in views:
        try:
            o = ofx(pid, pb, **({"view": view, "bloomAmount": 0.5} if pid == AIO else {}))
            if not np.isfinite(o).all(): ok, why = False, f"view {view}: non-finite output"
        except RuntimeError as ex:
            ok, why = False, str(ex)
    check(ok, f"{pid.split('.')[-1]}: NaN / Inf / huge input -> no crash, finite output" + ("" if ok else f"  ({why})"))

# =============================================================================
# =============================================================================
section("D2  DaviFilm Color + DaviFilm Texture (the All-in-One split in two)")
# =============================================================================
COLOR, TEXTURE = "com.davifilm.Color", "com.davifilm.Texture"
c_, a_ = ofx(COLOR, CHART), aio(CHART, halOn=0, bloomOn=0, grainOn=0)
check(np.array_equal(c_, a_), "Color == All-in-One without halation / bloom / grain (every pixel identical)")
names = lambda pid: {p[0] for p in params(pid)}
nA, nC, nT = names(AIO), names(COLOR), names(TEXTURE)
check(nA - {"nodeRole"} == nC | nT, "Color and Texture together have every All-in-One parameter")
check(not {"halAmount", "grainAmount", "bloomAmount", "gateWeave"} & nC and not {"exposure", "print", "contrast"} & nT, "each one only shows its own tools")
GRADED = save("graded", c_)
for disp in range(6):
    t_ = ofx(TEXTURE, GRADED, halOn=0, bloomOn=0, grainOn=0, display=disp)
    check(np.array_equal(t_.astype(np.float32), c_.astype(np.float32)), f"Texture with everything off changes nothing (display {disp})")
d0_ = ofx(COLOR, DISC)
h1_ = ofx(TEXTURE, save("graded_disc", d0_), grainOn=0)
r_ = ring(h1_, 8, 12) - ring(d0_, 8, 12)
check(r_[0] > 0.02 and r_[0] > r_[1] > r_[2] - 1e-3, f"Texture halation: a red glow around the light {np.round(r_, 3)}")
check(np.abs(far(h1_) - far(d0_)).max() < 1e-6, "Texture halation: far from lights the picture is untouched")
ref_ = ring(aio(DISC, grainOn=0), 8, 12) - ring(aio(DISC, grainOn=0, halOn=0), 8, 12)
check(0.4 < r_[0] / ref_[0] < 2.5, f"Texture halation is about as strong as the All-in-One's ({r_[0]:.3f} / {ref_[0]:.3f})")
f0_ = ofx(COLOR, FLAT)
gf_ = save("graded_flat", f0_)
g_ = [ofx(TEXTURE, gf_, frame=f, halOn=0) - f0_ for f in (0, 1)]
ga_ = (aio(FLAT, halOn=0) - aio(FLAT, halOn=0, grainOn=0))[:, 20:220]
gs_ = g_[0][:, 20:220].std() / ga_.std()
check(0.6 < gs_ < 1.6 and abs(g_[0].mean()) < 2e-3, f"Texture grain is about as strong as the All-in-One's (x{gs_:.2f})")
check(not np.array_equal(g_[0], g_[1]), "Texture grain moves from frame to frame")
i_, f_ = aio(CHART, view=19), aio(CHART)
check(np.array_equal(i_[120:], f_[120:]) and not np.array_equal(i_[:60, :200], f_[:60, :200]), "Performance Info: the final picture + a text box")

if not QUICK:
    section("E  Robustness: every parameter at min / max, every menu entry, odd frame sizes")
    small = save("small", logc3(ti.to_dwg(ti.scene(240, 135))))
    plist = ids
    def setting(job):                                # -> problem found, or None
        pid, name, val = job
        try:
            o = ofx(pid, small, **{name: val})
            return None if np.isfinite(o).all() and np.abs(o).max() <= 1e4 else f"{name}={val}"
        except RuntimeError as ex:
            return f"{name}={val} ({ex})"
    with ThreadPoolExecutor(os.cpu_count() or 4) as pool:   # (each render is its own process)
        for pid in plist:
            jobs = [(pid, name, val) for (name, t, dflt, lo, hi, nopt) in params(pid)
                    for val in (range(nopt) if t == "choice" else ([0, 1] if t == "bool" else [lo, hi]))]
            bad = [r for r in pool.map(setting, jobs) if r]
            check(not bad, f"{pid}: {len(jobs)} settings render finite" + ("" if not bad else f"  BAD: {bad[:6]}"))
    for w_, h_ in ((1, 1), (7, 3), (333, 77), (2, 600)):
        img = np.random.default_rng(1).uniform(0.05, 0.9, (h_, w_, 3)).astype(np.float32)
        p = save(f"size{w_}x{h_}", img)
        ok = True
        for view in range(20):
            try:
                o = aio(p, view=view, bloomAmount=0.5)
                ok &= bool(np.isfinite(o).all()) and o.shape == (h_, w_, 3)
            except RuntimeError:
                ok = False
        check(ok, f"All-in-One {w_}x{h_} picture, all 20 views")

    section("F  Speed (this machine: %d CPU threads)" % os.cpu_count())
    for name, w_, h_ in (("HD 1920x1080", 1920, 1080), ("UHD 3840x2160", 3840, 2160)):
        big = np.repeat(np.repeat(ti.logc3_encode(ti.to_dwg(ti.scene()) @ TO_AWG3), h_ // 540, 0), w_ // 960, 1).astype(np.float32)
        p = save("speed", big)
        for pid in (AIO, COLOR, TEXTURE, "com.davifilm.DaviFilm_RapidGrade"):
            r = subprocess.run([HOST, "render", pid, p, os.devnull, "0"], capture_output=True, text=True,
                               env=dict(os.environ, DF_BENCH_FRAMES="6"))
            ms = float(r.stdout.split("then ")[1].split()[0])
            print(f"       {pid.split('.')[-1]:22s} {name}: {ms:6.1f} ms/frame  ({1000 / ms:4.1f} fps, host image copy included)")

print(f"\nRESULT: {passes} passed, {len(fails)} failed")
for f in fails: print("  FAILED:", f)
sys.exit(1 if fails else 0)
