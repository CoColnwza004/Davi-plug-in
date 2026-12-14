r"""
DaviFilm physical film model - reference implementation (numpy).

    scene light -> camera negative (3 layers) -> developed dyes -> printer -> print film / paper -> projector -> display
                                               \-> lab scanner (Frontier / Noritsu style) -> display

Built from textbook photographic science (layer spectral sensitivities, characteristic D-log E curves,
inter-image (DIR) effects, coloured-coupler masking, printing density, print dyes viewed under a lamp).
All spectra are DaviFilm's own smooth parametric shapes on one 10 nm grid; no manufacturer data files and
no code from other film-emulation projects are used.

gen_film_data.py turns this into the tables of dctl/DaviFilm/DaviFilm_FilmData.h; the C version in
dctl/DaviFilm/DaviFilm_Film.h computes the same thing (tests/test_filmsim.py checks the two agree).
"""
import numpy as np

WL = np.arange(380.0, 731.0, 10.0)          # wavelength grid (nm)
N = len(WL)
ENC = 0.6                                   # film stage output: v = 0.18 * 10^(s (D - Dgrey) / enc)
DV_STEP = 0.1                               # neutral tables: visual density grid
DV_GRID = np.arange(0.0, 4.801, DV_STEP)
FLASH_NEG = 0.18 * 2.0 ** -4.5              # flashed negative: uniform pre-exposure, ~4.5 stops under grey


def g2(l, mu, s1, s2):
    """two-sided gaussian"""
    s = np.where(l < mu, s1, s2)
    return np.exp(-0.5 * ((l - mu) / s) ** 2)


def cmf(l=WL):
    """CIE 1931 2 deg colour matching functions (Wyman, Sloan & Shirley 2013 multi-lobe fit)"""
    x = 1.056 * g2(l, 599.8, 37.9, 31.0) + 0.362 * g2(l, 442.0, 16.0, 26.7) - 0.065 * g2(l, 501.1, 20.4, 26.2)
    y = 0.821 * g2(l, 568.8, 46.9, 40.5) + 0.286 * g2(l, 530.9, 16.3, 31.1)
    z = 1.217 * g2(l, 437.0, 11.8, 36.0) + 0.681 * g2(l, 459.0, 26.0, 13.8)
    return np.stack([x, y, z])


CMF = cmf()


def planck(T, l=WL):
    lm = l * 1e-9
    b = 1.0 / (lm ** 5 * (np.exp(1.4387769e-2 / (lm * T)) - 1.0))
    return b / b[np.argmin(abs(l - 560))]


def rgb_to_xyz(prim, white):
    P = np.array([[x / y, 1.0, (1 - x - y) / y] for x, y in prim]).T
    W = np.array([white[0] / white[1], 1.0, (1 - white[0] - white[1]) / white[1]])
    return P * np.linalg.solve(P, W)


D65 = (0.3127, 0.3290)
WHITE65 = np.array([0.95047, 1.0, 1.08883])
DWG_TO_XYZ = rgb_to_xyz([(0.8000, 0.3130), (0.1682, 0.9877), (0.0790, -0.1155)], D65)
XYZ_TO_DWG = np.linalg.inv(DWG_TO_XYZ)
R709_TO_XYZ = rgb_to_xyz([(0.64, 0.33), (0.30, 0.60), (0.15, 0.06)], D65)
XYZ_TO_709 = np.linalg.inv(R709_TO_XYZ)
R709_TO_DWG = XYZ_TO_DWG @ R709_TO_XYZ
BRADFORD = np.array([[0.8951, 0.2664, -0.1614], [-0.7502, 1.7135, 0.0367], [0.0389, -0.0685, 1.0296]])


def cat(src, dst):
    s, d = BRADFORD @ src, BRADFORD @ dst
    return np.linalg.inv(BRADFORD) @ np.diag(d / s) @ BRADFORD


def softplus(x):
    x = np.asarray(x, float)
    return np.where(x > 20.0, x, np.log1p(np.exp(np.minimum(x, 20.0))))


def ramp(x, h=0.15):
    """max(x, 0) with the corner rounded over |x| < h (C1, so LUTs interpolate it well)."""
    x = np.asarray(x, dtype=np.float64)
    return np.where(x <= -h, 0.0, np.where(x >= h, x, (x + h) ** 2 / (4.0 * h)))


def smooth(e0, e1, x):
    t = np.clip((x - e0) / (e1 - e0), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def hd_curve(x, gamma, dmin, dmid, dmax, toe, sh):
    """characteristic curve: density vs log10 exposure (0 = grey).  Straight line of slope gamma through
    dmid, soft toe down to dmin, soft shoulder up to dmax (toe / sh = softness in density units)."""
    d1 = toe * softplus((dmid - dmin + gamma * x) / toe)
    top = dmax - dmin
    return dmin + top - sh * softplus((top - d1) / sh)


# ---------------------------------------------------------------------------------------------
#  scene light -> layer exposure.  Film layers do not see colour like the camera: the best 3x3 from
#  camera RGB (DaVinci Wide Gamut linear) to layer exposures, fitted over many smooth reflectances.
# ---------------------------------------------------------------------------------------------
def _training_reflectances():
    rng = np.random.default_rng(7)
    R = []
    for mu in np.arange(400, 701, 12):
        for w in (25, 45, 80):
            for a in (0.3, 0.6, 0.9):
                R.append(0.05 + a * np.exp(-0.5 * ((WL - mu) / w) ** 2))
    for e in np.arange(420, 681, 15):
        for w in (10, 25):
            s = 1 / (1 + np.exp(-(WL - e) / w))
            R.append(0.05 + 0.85 * s)
            R.append(0.05 + 0.85 * (1 - s))
    for _ in range(300):
        k = rng.normal(size=6)
        b = sum(k[i] * np.cos(np.pi * i * (WL - 380) / 350) for i in range(6))
        R.append(1 / (1 + np.exp(-b)) * 0.9 + 0.03)
    return np.array(R)


REFL = _training_reflectances()


def fit_exposure_matrix(S, T=6504.0):
    ill = planck(T)
    xyz = (REFL * ill) @ CMF.T
    xyz = xyz / (ill @ CMF[1])
    rgb = xyz @ XYZ_TO_DWG.T
    e = (REFL * ill) @ S.T
    w = 1.0 / (0.05 + rgb.mean(axis=1))
    M = np.linalg.lstsq(rgb * w[:, None], e * w[:, None], rcond=None)[0].T
    return M / (M @ np.ones(3))[:, None]      # a neutral exposes every layer the same (film balanced to the camera)


def sens(mu, s1, s2):
    return g2(WL, mu, s1, s2)


# ---------------------------------------------------------------------------------------------
#  dyes: main absorption band + unwanted side bands.  Coloured couplers (the orange mask) cancel the
#  side bands of a negative as the dye forms and leave a constant orange base instead.
# ---------------------------------------------------------------------------------------------
class DyeSet:
    def __init__(self, main, sides):
        self.main = np.stack([g2(WL, *m) for m in main])
        self.side = np.stack([sum((a * np.exp(-0.5 * ((WL - mu) / s) ** 2) for mu, s, a in sd), np.zeros(N))
                              for sd in sides])
        self.full = self.main + self.side

    def eff(self, mask):
        return self.main + (1.0 - mask) * self.side

    def base(self, mask):
        return 0.04 + mask * 1.1 * self.side.sum(0)


NEG_DYES = [   # order = dye set id in the C tables
    ("kodak_ecn", DyeSet([(690, 60, 45), (548, 36, 38), (450, 28, 36)],
                         [[(560, 40, 0.10), (440, 35, 0.07)], [(440, 30, 0.22), (650, 40, 0.03)], [(520, 30, 0.08)]])),
    ("kodak_c41", DyeSet([(680, 60, 48), (545, 36, 40), (448, 28, 36)],
                         [[(560, 40, 0.12), (440, 35, 0.08)], [(440, 30, 0.24), (650, 40, 0.04)], [(520, 30, 0.10)]])),
    ("fuji_c41", DyeSet([(675, 58, 50), (540, 34, 40), (446, 28, 34)],
                        [[(560, 40, 0.13), (440, 35, 0.08)], [(440, 30, 0.20), (640, 40, 0.06)], [(515, 30, 0.10)]])),
    ("e6_kodak", DyeSet([(655, 50, 60), (550, 34, 38), (445, 42, 34)],
                        [[(560, 40, 0.16), (440, 35, 0.09)], [(440, 30, 0.20), (640, 40, 0.05)], [(520, 30, 0.12)]])),
    ("e6_fuji", DyeSet([(650, 48, 58), (545, 32, 36), (442, 40, 32)],
                       [[(560, 40, 0.13), (440, 35, 0.08)], [(440, 30, 0.15), (640, 40, 0.04)], [(520, 30, 0.10)]])),
]
NEG_DYE_ID = {n: i for i, (n, _) in enumerate(NEG_DYES)}
PRINT_DYES = {
    "kodak": DyeSet([(662, 55, 62), (546, 40, 42), (445, 45, 40)],
                    [[(550, 40, 0.10), (440, 30, 0.07)], [(440, 30, 0.14), (650, 40, 0.03)], [(520, 30, 0.06)]]),
    "premier": DyeSet([(665, 52, 60), (548, 36, 40), (447, 45, 38)],
                      [[(550, 40, 0.06), (440, 30, 0.04)], [(440, 30, 0.09), (650, 40, 0.02)], [(520, 30, 0.04)]]),
    "fuji": DyeSet([(655, 56, 64), (540, 40, 44), (442, 45, 40)],
                   [[(550, 40, 0.12), (440, 30, 0.08)], [(440, 30, 0.14), (640, 40, 0.05)], [(515, 30, 0.08)]]),
    "paper": DyeSet([(650, 58, 66), (542, 42, 46), (440, 46, 42)],
                    [[(550, 40, 0.12), (440, 30, 0.08)], [(440, 30, 0.14), (640, 40, 0.05)], [(515, 30, 0.08)]]),
}


def view_matrix(V, base_T):
    """K (3 x N): transmittance spectrum -> DaVinci Wide Gamut linear, the clear base adapted to D65 white = 1"""
    VC = (V * CMF) / (V @ CMF[1])
    w = VC @ base_T
    A = XYZ_TO_DWG @ cat(w / w[1], WHITE65)
    return (A @ VC) / w[1]


def neutral_table(dyes, base, K):
    """for each visual density on DV_GRID, the dye amounts that look neutral (relative to the clear base)"""
    def rgb(D):
        return K @ 10 ** -(D @ dyes + base)
    w = rgb(np.zeros(3))
    out, D = [], np.zeros(3)
    for dv in DV_GRID:
        tgt = np.log10(w * 10 ** -dv)
        for _ in range(60):
            r = np.log10(np.maximum(rgb(D), 1e-14))
            err = r - tgt
            if abs(err).max() < 1e-7:
                break
            J = np.zeros((3, 3))
            for k in range(3):
                d = np.zeros(3); d[k] = 1e-4
                J[:, k] = (np.log10(np.maximum(rgb(D + d), 1e-14)) - r) / 1e-4
            D = np.clip(D - np.clip(np.linalg.solve(J, err), -1.0, 1.0), 0.0, 8.0)
        out.append(D.copy())
    return np.array(out)


def interp_table(tab, x):
    """linear interpolation in a DV_GRID table (clamped) - the same as the C code"""
    f = np.clip(np.asarray(x, float) / DV_STEP, 0.0, len(DV_GRID) - 1.000001)
    i = np.floor(f).astype(int)
    t = f - i
    return tab[i] * (1 - t) + tab[i + 1] * t


# reference printing sensitivity (print film layers x 3200 K printer lamp) for printing density
def _print_w(sR=(690, 18, 16), sG=(545, 18, 18), sB=(450, 20, 18), lamp=3200.0):
    W = np.stack([sens(*sR), sens(*sG), sens(*sB)]) * planck(lamp)
    return W / W.sum(1, keepdims=True)


REF_W = _print_w()
SCAN_W = np.stack([g2(WL, 655, 14, 14), g2(WL, 540, 14, 14), g2(WL, 455, 14, 14)])
SCAN_W = SCAN_W / SCAN_W.sum(1, keepdims=True)
PROJ_T = 3400.0                              # slide projector lamp


# ---------------------------------------------------------------------------------------------
#  camera film
# ---------------------------------------------------------------------------------------------
KIND_NEG, KIND_REV, KIND_BW = 0, 1, 2


class Stock:
    def __init__(self, name, kind="neg", sensB=(445, 25, 30), sensG=(545, 28, 26), sensR=(645, 26, 20),
                 sens_mix=None, gamma=(0.6, 0.6, 0.6), dmin=(0.25, 0.25, 0.25), dmid=(1.1, 1.1, 1.1),
                 dmax=(3.0, 3.0, 3.0), toe=0.12, sh=0.35, dir=0.3, dirmix=None, dyes="kodak_ecn", mask=0.85,
                 silver=0.0, cross=0, enc=None, fourth=0.0, tsh=(0, 0, 0), thi=(0, 0, 0), cast=(0, 0, 0)):
        self.name = name
        self.kind = {"neg": KIND_NEG, "rev": KIND_REV, "bw": KIND_BW}[kind]
        S = np.stack([sens(*sensR), sens(*sensG), sens(*sensB)])
        if fourth:                               # Fuji 4th (cyan sensitive) layer: inhibits the red layer near 505 nm
            S[0] = S[0] - fourth * np.exp(-0.5 * ((WL - 505.0) / 22.0) ** 2)
        if sens_mix is not None:                 # unusual stocks (LomoChrome): layers see other colours
            S = np.array(sens_mix) @ S
        if self.kind == KIND_BW:
            S = np.repeat(S.sum(0, keepdims=True), 3, 0)
        self.M = fit_exposure_matrix(S)
        self.gamma = np.array(gamma, float); self.dmin = np.array(dmin, float)
        self.dmid = np.array(dmid, float); self.dmax = np.array(dmax, float)
        self.toe, self.sh, self.dir = float(toe), float(sh), float(dir)
        self.P = np.array(dirmix if dirmix is not None else [[0, .5, .5], [.5, 0, .5], [.5, .5, 0]], float)
        self.dyes = NEG_DYE_ID[dyes] if self.kind != KIND_BW else 0
        self.mask = float(mask) if self.kind == KIND_NEG else 0.0
        self.silver, self.cross = float(silver), int(cross)
        self.tsh, self.thi = np.array(tsh, float), np.array(thi, float)   # shadow / highlight colour (+ = more of it)
        self.cast = np.array(cast, float)                                  # colour cast at every level (redscale ...)
        self.enc = float(enc if enc is not None else (1.8 if self.kind == KIND_REV else ENC))
        ds = NEG_DYES[self.dyes][1]
        # negative: printing density -> dye amounts (through the reference printer)
        self.Ainv, self.Abase = self._printing(ds.eff(self.mask), ds.base(self.mask))
        # reversal developed as a negative (cross process): no mask
        self.AinvX, self.AbaseX = self._printing(ds.full, np.full(N, 0.04))

    @staticmethod
    def _printing(eff, base):
        A = REF_W @ eff.T
        return np.linalg.inv(A), -np.log10(REF_W @ 10 ** -base)


class Prepared:
    """a stock with the lab process applied (what the C code computes per pixel from the tables)"""
    def __init__(self, st, proc=0, amt=1.0, contrast=1.0):
        self.st = st
        self.kind = st.kind
        self.gamma = st.gamma.copy(); self.dmin = st.dmin.copy(); self.dmid = st.dmid.copy(); self.dmax = st.dmax.copy()
        self.toe, self.sh, self.dir = st.toe, st.sh, st.dir
        self.silver = st.silver
        self.flash = 0.0
        self.cross = st.cross
        n = {1: 1, 2: 2, 3: 3, 4: -1, 5: -2}.get(proc, 0) * amt
        if n > 0:
            self.gamma = self.gamma * (1 + 0.14 * n); self.dmin = self.dmin + 0.03 * n
        elif n < 0:
            self.gamma = self.gamma * (1 + 0.10 * n); self.dmin = self.dmin + 0.015 * n
        if proc == 6: self.silver += 0.7 * amt
        if proc == 7: self.silver += 0.35 * amt
        if proc == 8:
            if st.kind == KIND_REV:
                self.cross = 1 if amt >= 0.5 else 0
            elif st.kind == KIND_NEG:
                self.gamma = self.gamma * (1.0 + amt * np.array([0.0, 0.08, 0.22]))
                self.dir += 0.15 * amt
        if proc == 9: self.flash = amt
        if self.cross and st.kind == KIND_REV:      # slide film in C-41: a negative without the orange mask
            self.kind = KIND_NEG
            self.gamma = np.full(3, 0.95) * (self.gamma / 1.8)
            self.dmin = np.full(3, 0.20); self.dmid = np.full(3, 1.10); self.dmax = np.full(3, 3.4)
            self.toe, self.sh = 0.10, 0.30
        self.gamma = self.gamma * contrast
        self.sgn = -1.0 if self.kind == KIND_REV else 1.0
        self.Dg0 = self.curve(np.zeros(3))
        self.Dg = self.add_silver(self.Dg0)
        crossed = self.cross and st.kind == KIND_REV
        self.Ainv, self.Abase = (st.AinvX, st.AbaseX) if crossed else (st.Ainv, st.Abase)
        ds = NEG_DYES[st.dyes][1]
        if crossed or st.kind == KIND_REV:
            self.eff, self.base = ds.full, np.full(N, 0.04)
        else:
            self.eff, self.base = ds.eff(st.mask), ds.base(st.mask)

    def add_silver(self, D):
        """bleach bypass / ENR: retained silver = neutral density where the film is dense"""
        if not self.silver:
            return D
        return D + self.silver * ramp(D.mean(-1, keepdims=True) - self.dmin.min())

    def curve(self, x):
        return np.stack([hd_curve(self.sgn * x[..., i], self.gamma[i], self.dmin[i], self.dmid[i], self.dmax[i],
                                  self.toe, self.sh) for i in range(3)], -1)

    def develop(self, lin, sat=1.0, warmth=0.0, mono=False):
        """scene linear DWG -> channel densities (printing density / slide channel density)"""
        E = lin @ self.st.M.T + self.flash * FLASH_NEG
        E = E * np.array([2.0 ** (0.3 * warmth), 1.0, 2.0 ** (-0.3 * warmth)])
        x = np.log10(np.maximum(E, 1e-7) / 0.18)
        if mono and self.st.kind != KIND_BW:
            x = np.repeat((x @ np.array([0.25, 0.62, 0.13]))[..., None], 3, -1)
        D = self.curve(x)
        xm = x.mean(-1, keepdims=True)
        ws = 1.0 - smooth(-1.2, 0.0, xm); wh = smooth(0.0, 1.2, xm)
        D = D + self.sgn * (self.st.tsh * ws + self.st.thi * wh + self.st.cast)
        g = self.gamma * self.sgn
        n = (D - self.Dg0) / g
        n = n + self.dir * (n - n @ self.st.P.T)
        m = n.mean(-1, keepdims=True)
        n = m + sat * max(1.0 - 0.45 * self.silver, 0.2) * (n - m)   # retained silver hides the dyes
        return self.add_silver(self.Dg0 + n * g)

    def encode(self, D):
        return 0.18 * 10 ** (self.sgn * (D - self.Dg) / self.st.enc)

    def decode(self, v):
        return self.Dg + self.sgn * self.st.enc * np.log10(np.maximum(v, 1e-10) / 0.18)

    def spectral(self, D):
        """spectral density of the developed film"""
        if self.st.kind == KIND_BW:
            out = D.mean(-1, keepdims=True) * (1.0 + 0.0006 * (560.0 - WL))
        elif self.kind == KIND_REV:
            out = rev_dyes(self.st.dyes, D) @ self.eff + self.base
        else:
            out = (D - self.Abase) @ self.Ainv.T @ self.eff + self.base
        return out


# slide films viewed on a projector: neutral tables + view matrices per E-6 dye set
REV_VIEW = {}


def rev_view(dye_id):
    if dye_id not in REV_VIEW:
        ds = NEG_DYES[dye_id][1]
        base = np.full(N, 0.04)
        K = view_matrix(planck(PROJ_T), 10 ** -base)
        REV_VIEW[dye_id] = (K, neutral_table(ds.full, base, K))
    return REV_VIEW[dye_id]


def rev_dyes(dye_id, D):
    tab = rev_view(dye_id)[1]
    return np.stack([interp_table(tab[:, i], D[..., i]) for i in range(3)], -1)


# ---------------------------------------------------------------------------------------------
#  print film / paper / lab scan
# ---------------------------------------------------------------------------------------------
PK_FILM, PK_PAPER, PK_BW, PK_SCAN = 0, 1, 2, 3


class Print:
    def __init__(self, name, kind="film", sensR=(690, 18, 16), sensG=(545, 18, 18), sensB=(450, 20, 18),
                 lamp=3200.0, gamma=(2.7, 2.7, 2.7), dmin=0.06, dmax=(4.0, 4.0, 4.0), toe=0.2, sh=0.5,
                 dyes="kodak", view=5400.0, aim=0.95, flare=0.0, lab=(1.0, 1.0, 1.25, 0.0, 0.0, 0.0)):
        self.name = name
        self.kind = {"film": PK_FILM, "paper": PK_PAPER, "bw": PK_BW, "scan": PK_SCAN}[kind]
        self.W = _print_w(sensR, sensG, sensB, lamp)
        self.gamma = np.array(gamma, float); self.dmin = float(dmin); self.dmax = np.array(dmax, float)
        self.toe, self.sh, self.aim, self.flare = float(toe), float(sh), float(aim), float(flare)
        self.lab = np.array(lab, float)    # scan: contrast, saturation, tone curve c, balance r g b
        V = planck(view)
        if self.kind in (PK_FILM, PK_PAPER):
            ds = PRINT_DYES[dyes]
            self.dyes = ds.full
            self.K = view_matrix(V, np.full(N, 10 ** -self.dmin))
            self.ntab = neutral_table(self.dyes, np.full(N, self.dmin), self.K)
        else:
            self.dyes = np.zeros((3, N)); self.K = np.zeros((3, N)); self.ntab = np.zeros((len(DV_GRID), 3))


def tone(x, c, mid=0.1246, toe=0.008, white=6.5):
    """= df_tone_apply() of DaviFilm_Core.h"""
    def kk():
        m = 0.5 * (mid + np.sqrt(mid * mid + 4 * mid * toe))
        m = np.clip(m, 0.001, 0.95)
        return 0.18 * ((1 - m) / m) ** (1 / c)
    k = kk()
    def raw(v):
        v = np.maximum(v, 0.0)
        return np.where(v > 0, v ** c / (v ** c + k ** c), 0.0)
    d = raw(x); d = d * d / (d + toe)
    w = raw(0.18 * 2 ** white); w = w * w / (w + toe)
    return d / w


def render_print(pp, pr, v, lights=(0, 0, 0), pexpo=0.0, pcon=1.0, black=0.0, roll=0.0, flash=0.0,
                 psilver=0.0, mono=False):
    """film-stage output v (encoded densities) -> DaVinci Wide Gamut display-linear (before display encoding)"""
    D = pp.decode(v)
    lights = np.asarray(lights, float)
    if pp.kind == KIND_REV and pr.kind != PK_BW:      # slide (projected or scanned): the film itself is the picture
        K, _ = rev_view(pp.st.dyes)
        T = 10 ** -(pp.spectral(D))
        o = T @ K.T * 2.0 ** pexpo + pr.flare
        if mono:
            o = np.repeat((o @ np.array([0.2741, 0.8736, -0.1477]))[..., None], 3, -1)
        return o
    if pr.kind == PK_SCAN:
        def sd(Dx):
            return -np.log10(np.maximum(10 ** -pp.spectral(Dx) @ SCAN_W.T, 1e-14))
        h = np.log10(2.0) * 0.5
        sg = sd(pp.Dg)
        ss = (sd(pp.add_silver(pp.curve(np.full(3, h)))) - sd(pp.add_silver(pp.curve(np.full(3, -h))))) / (2 * h)
        x = (sd(D) - sg) / ss
        con, sat, c = pr.lab[0], pr.lab[1], pr.lab[2]
        y = 0.18 * 10 ** (x * con * pcon + pr.lab[3:6] + 0.025 * lights) * 2.0 ** pexpo
        if mono:
            y = np.repeat(y.mean(-1, keepdims=True), 3, -1)
        m = y.mean(-1, keepdims=True)
        y = m + sat * (y - m)
        o = tone(np.maximum(y, 0.0), c)
        return o @ R709_TO_DWG.T
    T = 10 ** -pp.spectral(D)
    E = T @ pr.W.T
    Eg = 10 ** -pp.spectral(pp.Dg) @ pr.W.T
    e = E / Eg * 10 ** (-0.025 * lights) * 2.0 ** -pexpo + 0.06 * flash      # more printer light = darker print
    x = np.log10(np.maximum(e, 1e-10))
    top = (pr.dmax - pr.dmin) * (1.0 + 0.15 * black)
    toe = max(pr.toe * (1.0 + 0.6 * roll), 0.04)
    Dv = np.stack([hd_curve(x[..., i], pr.gamma[i] * pcon, 0.0, pr.aim, top[i], toe, pr.sh) for i in range(3)], -1)
    Dv = Dv + 0.3 * black * ramp(Dv - pr.aim)                    # deeper / lifted blacks
    if mono or pr.kind == PK_BW:
        Dv = np.repeat(Dv.mean(-1, keepdims=True), 3, -1)
    sil = psilver * 0.6 * ramp(Dv.mean(-1, keepdims=True) - pr.aim)   # silver kept where the print is dense
    if pr.kind == PK_BW:
        return np.repeat(10 ** -(Dv[..., :1] + sil), 3, -1) + pr.flare
    dy = np.stack([interp_table(pr.ntab[:, i], Dv[..., i]) for i in range(3)], -1)
    T = 10 ** -(dy @ pr.dyes + pr.dmin + sil)
    return T @ pr.K.T + pr.flare


def render(st, pr, lin, proc=0, amt=1.0, contrast=1.0, sat=1.0, warmth=0.0, mono=False, **pk):
    pp = Prepared(st, proc, amt, contrast)
    v = pp.encode(pp.develop(lin, sat, warmth, mono))
    if mono or st.kind == KIND_BW:
        v = np.repeat(v.mean(-1, keepdims=True), 3, -1)
    if pr is None:
        return v
    return render_print(pp, pr, v, mono=mono, **pk)
