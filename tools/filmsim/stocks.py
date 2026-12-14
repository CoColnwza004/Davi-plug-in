"""DaviFilm film library for the physical model (colour only; grain / halation live in DaviFilm_Core.h).
Order = ids of the Negative Film Stock / Print Stock menus.  Each entry is DaviFilm's own description of how
that film is known to behave (contrast, latitude, colour rendering, saturation) - not measured data."""
from filmsim import Stock, Print

D0, DM = (0.12, 0.12, 0.12), (1.1, 1.1, 1.1)


def neg(name, gam=(0.6, 0.6, 0.6), **k):
    k.setdefault("dmin", D0); k.setdefault("dmid", DM)
    return Stock(name, "neg", gamma=gam, **k)


def ecn(name, gam=(0.60, 0.60, 0.60), **k):          # Kodak motion picture (ECN-2)
    k.setdefault("dmax", (3.2, 3.1, 3.0))
    return neg(name, gam, dyes="kodak_ecn", mask=0.85, **k)


def c41(name, gam=(0.60, 0.60, 0.60), dyes="kodak_c41", mask=0.8, **k):
    k.setdefault("dmax", (3.0, 2.9, 2.8))
    return neg(name, gam, dyes=dyes, mask=mask, **k)


def fuji(name, gam, **k):
    k.setdefault("fourth", 0.18)
    return c41(name, gam, dyes="fuji_c41", mask=k.pop("mask", 0.85), **k)


def rev(name, g=1.8, dyes="e6_kodak", **k):
    k.setdefault("dir", 0.4)
    return Stock(name, "rev", gamma=k.pop("gam", (g, g, g)), dmin=(0.12, 0.12, 0.12), dmid=(0.95, 0.95, 0.95),
                 dmax=(3.6, 3.6, 3.6), toe=k.pop("toe", 0.15), sh=k.pop("sh", 0.25), dyes=dyes, mask=0.0, **k)


def bw(name, g=0.62, red=1.0, toe=0.14, sh=0.4, sensR=(640, 30, 22), green=1.0, blue=1.0):
    # panchromatic: one layer; 'red' = how far the red sensitivity reaches (Tri-X / HP5 more, Acros less,
    # orthochromatic film none, infrared film far more)
    return Stock(name, "bw", gamma=(g, g, g), dmin=D0, dmid=DM, dmax=(2.6, 2.6, 2.6), toe=toe, sh=sh, dir=0.0,
                 sens_mix=[[red, green, blue]] * 3, sensR=sensR)


# LomoChrome: the layers are sensitised to "wrong" colours (rows: cyan, magenta, yellow forming layer;
# columns: red, green, blue light)
PURPLE = [[1.00, 0.75, 0.15], [0.15, 0.0, 0.90], [0.05, 0.60, 0.55]]
TURQUOISE = [[0.0, 0.25, 0.85], [0.70, 0.40, 0.70], [0.80, 0.40, 0.15]]
# Aerochrome-style colour infrared (yellow filter): foliage -> red / magenta, reds -> yellow-green
AEROCHROME = [[0.25, 1.0, 0.0], [1.0, 0.05, 0.0], [0.0, 0.5, 0.35]]

STOCKS = [
    # ---- DaviFilm originals (0..9)
    neg("DaviFilm Clean Neutral", dir=0.0, toe=0.06, sh=0.2, dmax=(3.6, 3.6, 3.6), dyes="kodak_ecn", mask=1.0),
    ecn("DaviFilm DV-250D Daylight", (0.62, 0.60, 0.57), dir=0.32, dmax=(3.3, 3.0, 2.7),
        tsh=(-0.02, 0.0, 0.03), thi=(0.05, 0.02, -0.04)),
    ecn("DaviFilm DV-500T Tungsten Cine", (0.56, 0.59, 0.64), dir=0.26, dmax=(3.5, 3.0, 2.6), toe=0.16, sensR=(650, 26, 22),
        tsh=(-0.07, 0.01, 0.06), thi=(0.07, 0.02, -0.04)),
    c41("DaviFilm DV-400 Portrait", (0.52, 0.52, 0.50), dir=0.40, sensR=(635, 24, 20), toe=0.16, thi=(0.03, 0.02, -0.01)),
    c41("DaviFilm DV-200 Golden", (0.64, 0.60, 0.55), dir=0.38, sensG=(551, 30, 30), mask=0.7,
        tsh=(0.01, 0.01, -0.01), thi=(0.06, 0.04, -0.05)),
    rev("DaviFilm DV-100 Slide", dir=0.5, tsh=(0.0, 0.0, 0.02), thi=(0.01, 0.01, 0.0)),
    fuji("DaviFilm DV-800 Night", (0.50, 0.54, 0.55), dir=0.2, toe=0.2, tsh=(-0.04, 0.04, 0.03)),
    ecn("DaviFilm Bleach Bypass", (0.64, 0.64, 0.64), dir=0.1, silver=0.4, thi=(0.01, 0.01, 0.0)),
    rev("DaviFilm Cross Process", dir=0.6, cross=1),
    bw("DaviFilm DV-400 Mono BW"),
    # ---- Kodak motion picture: fine, neutral, wide latitude; 500T softer with teal shadows / amber highlights
    ecn("Kodak Vision3 50D 5203", (0.65, 0.64, 0.62), dir=0.40, toe=0.10, tsh=(0.0, 0.0, 0.01), thi=(0.02, 0.01, -0.02)),
    ecn("Kodak Vision3 250D 5207", (0.61, 0.60, 0.58), dir=0.30, tsh=(-0.01, 0.0, 0.02), thi=(0.04, 0.02, -0.03)),
    ecn("Kodak Vision3 200T 5213", (0.58, 0.60, 0.62), dir=0.27, sensR=(648, 26, 21), tsh=(-0.03, 0.0, 0.03), thi=(0.03, 0.01, -0.02)),
    ecn("Kodak Vision3 500T 5219", (0.55, 0.58, 0.62), dir=0.20, toe=0.18, sensR=(650, 27, 22), dmax=(3.5, 3.3, 3.0),
        tsh=(-0.05, 0.0, 0.05), thi=(0.05, 0.015, -0.04)),
    rev("Kodak Ektachrome 100D (reversal)", dir=0.35, gam=(1.75, 1.8, 1.85), tsh=(0.0, 0.0, 0.02)),
    bw("Kodak Double-X 5222 (B&W)", g=0.66, red=0.8),
    # ---- Kodak stills
    c41("Kodak Portra 160", (0.54, 0.54, 0.52), dir=0.45, sensR=(636, 24, 19), thi=(0.02, 0.01, -0.01)),
    c41("Kodak Portra 400", (0.52, 0.52, 0.49), dir=0.42, sensR=(636, 24, 19), toe=0.15, tsh=(0.0, 0.01, 0.01), thi=(0.03, 0.015, -0.02)),
    c41("Kodak Portra 800", (0.55, 0.55, 0.52), dir=0.44, sensR=(638, 25, 20), toe=0.17, tsh=(-0.01, 0.01, 0.02), thi=(0.04, 0.02, -0.03)),
    c41("Kodak Ektar 100", (0.70, 0.70, 0.69), dir=0.52, sensR=(642, 22, 18), sensG=(548, 25, 22), tsh=(0.0, -0.01, 0.02), thi=(0.01, 0.0, -0.01)),
    c41("Kodak Gold 200", (0.66, 0.61, 0.56), dir=0.40, sensG=(551, 30, 30), mask=0.7, tsh=(0.01, 0.01, -0.01), thi=(0.05, 0.03, -0.05)),
    c41("Kodak UltraMax 400", (0.68, 0.64, 0.59), dir=0.42, sensG=(550, 30, 28), mask=0.7, tsh=(-0.01, 0.0, 0.01), thi=(0.04, 0.02, -0.04)),
    c41("Kodak ColorPlus 200", (0.62, 0.58, 0.55), dir=0.25, sensG=(551, 32, 30), mask=0.55, tsh=(0.01, 0.02, -0.01), thi=(0.04, 0.03, -0.04)),
    rev("Kodak Ektachrome E100 (slide)", dir=0.45, gam=(1.75, 1.8, 1.85), tsh=(0.0, 0.0, 0.02)),
    bw("Kodak Tri-X 400 (B&W)", g=0.66, red=1.15, toe=0.2),
    bw("Kodak T-Max 400 (B&W)", g=0.62, toe=0.1, sh=0.3),
    # ---- Fujifilm: 4th colour layer (clean greens), cooler / greener balance
    fuji("Fujifilm Eterna 500T", (0.50, 0.52, 0.52), dir=0.12, toe=0.18, tsh=(-0.03, 0.02, 0.02), thi=(0.0, 0.02, 0.0)),
    fuji("Fujifilm Eterna Vivid 500", (0.60, 0.62, 0.62), dir=0.45, tsh=(-0.02, 0.01, 0.02)),
    fuji("Fujifilm Reala 500D", (0.58, 0.58, 0.58), dir=0.30, tsh=(0.0, 0.01, 0.0)),
    fuji("Fujifilm Pro 400H", (0.50, 0.53, 0.54), dir=0.25, fourth=0.25, toe=0.17, mask=0.8, tsh=(-0.03, 0.02, 0.02), thi=(-0.01, 0.02, 0.01)),
    fuji("Fujifilm Superia X-TRA 400", (0.62, 0.64, 0.62), dir=0.40, sensG=(540, 26, 26), mask=0.8, tsh=(-0.02, 0.03, 0.0), thi=(0.0, 0.02, -0.01)),
    fuji("Fujifilm Fujicolor C200", (0.60, 0.62, 0.60), dir=0.32, sensG=(542, 28, 28), mask=0.7, fourth=0.0, tsh=(-0.01, 0.02, 0.0), thi=(0.01, 0.02, -0.01)),
    rev("Fujifilm Velvia 50 (slide)", g=2.0, dir=0.7, dyes="e6_fuji", sensG=(548, 22, 22), sensR=(642, 22, 18), tsh=(0.01, -0.01, 0.03)),
    rev("Fujifilm Provia 100F (slide)", dir=0.45, dyes="e6_fuji"),
    bw("Fujifilm Acros 100 II (B&W)", g=0.64, red=0.6, toe=0.1, sh=0.3),
    # ---- CineStill (Vision3 without remjet, developed in C-41)
    ecn("CineStill 800T", (0.62, 0.66, 0.72), dir=0.24, toe=0.16, sensR=(650, 27, 22), dmax=(3.3, 3.1, 2.8), tsh=(-0.06, 0.0, 0.06), thi=(0.06, 0.01, -0.04)),
    ecn("CineStill 50D", (0.68, 0.66, 0.64), dir=0.34, toe=0.10, thi=(0.03, 0.01, -0.02)),
    ecn("CineStill 400D", (0.66, 0.65, 0.63), dir=0.30, toe=0.13, tsh=(-0.01, 0.0, 0.02), thi=(0.04, 0.02, -0.03)),
    # ---- Lomography
    c41("Lomography Color Negative 100", (0.66, 0.64, 0.60), dir=0.50, mask=0.65, thi=(0.04, 0.02, -0.03)),
    c41("Lomography Color Negative 400", (0.68, 0.64, 0.60), dir=0.50, mask=0.6, tsh=(0.0, 0.02, 0.01), thi=(0.05, 0.02, -0.03)),
    c41("Lomography Color Negative 800", (0.64, 0.62, 0.60), dir=0.45, mask=0.6, dyes="fuji_c41", toe=0.18, tsh=(-0.02, 0.03, 0.02), thi=(0.04, 0.02, -0.03)),
    c41("LomoChrome Purple", dir=0.3, sens_mix=PURPLE, mask=0.6),
    c41("LomoChrome Metropolis", (0.69, 0.69, 0.69), dir=-0.45, mask=0.6, thi=(0.03, 0.03, 0.0)),
    c41("LomoChrome Turquoise", dir=0.3, sens_mix=TURQUOISE, mask=0.6),
    bw("Lomography Berlin Kino 400 (B&W)", g=0.56, red=0.9, toe=0.22, sh=0.5),
    bw("Lomography Lady Grey 400 (B&W)", g=0.64, toe=0.18),
    # ---- Ilford / Harman
    bw("Ilford HP5 Plus 400 (B&W)", g=0.62, red=1.2, toe=0.2, sh=0.5),
    bw("Ilford FP4 Plus 125 (B&W)", g=0.66, toe=0.12),
    bw("Ilford Delta 3200 (B&W)", g=0.52, red=1.25, toe=0.28, sh=0.5),
    bw("Ilford Pan F Plus 50 (B&W)", g=0.74, red=0.9, toe=0.1, sh=0.3),
    bw("Ilford XP2 Super 400 (B&W)", g=0.55, toe=0.16, sh=0.6),
    c41("Harman Phoenix 200", (0.78, 0.70, 0.58), dir=0.55, mask=0.35, dmax=(3.0, 2.8, 2.4), tsh=(-0.03, 0.0, 0.04), thi=(0.08, 0.03, -0.04)),
    # ---- v1.4 additions (ids 52..73)
    rev("Kodak Kodachrome 64 (slide)", dir=0.55, gam=(1.8, 1.85, 1.9), sensR=(640, 22, 18), cast=(0.02, 0.0, -0.02), tsh=(0.02, 0.0, -0.01)),
    c41("Kodak Pro Image 100", (0.66, 0.62, 0.57), dir=0.45, sensG=(551, 30, 30), mask=0.7, tsh=(0.01, 0.01, -0.01), thi=(0.06, 0.04, -0.05)),
    c41("Kodak Aerochrome III (infrared)", (0.64, 0.64, 0.64), dir=0.35, sens_mix=AEROCHROME, mask=0.6),
    rev("Fujifilm Velvia 100 (slide)", g=1.9, dir=0.62, dyes="e6_fuji", sensG=(548, 23, 22), tsh=(0.01, -0.01, 0.025)),
    fuji("Fujifilm Natura 1600", (0.48, 0.50, 0.50), dir=0.2, toe=0.22, tsh=(-0.03, 0.03, 0.02)),
    fuji("Fujifilm Superia 200", (0.62, 0.64, 0.62), dir=0.35, sensG=(540, 27, 26), mask=0.8, tsh=(-0.03, 0.03, 0.0), thi=(0.0, 0.02, -0.01)),
    c41("Agfa Vista 200", (0.64, 0.62, 0.60), dyes="fuji_c41", dir=0.48, sensR=(640, 22, 18), tsh=(-0.01, 0.0, 0.02), thi=(0.02, 0.01, -0.01)),
    rev("Agfa Precisa CT 100 (slide)", dir=0.45, dyes="e6_fuji", gam=(1.75, 1.8, 1.8), tsh=(-0.01, 0.01, 0.03)),
    bw("Agfa APX 100 (B&W)", g=0.66, red=0.9, toe=0.12, sh=0.35),
    c41("Lomography Redscale XR 50-200", (0.62, 0.60, 0.58), dir=0.25, mask=0.6, cast=(0.30, 0.0, -0.40), tsh=(0.08, -0.04, -0.08), thi=(0.03, 0.06, -0.08)),
    c41("LomoChrome Color '92", (0.56, 0.54, 0.50), dir=0.2, mask=0.55, toe=0.2, cast=(0.03, 0.03, -0.04), tsh=(0.01, 0.03, 0.0), thi=(0.05, 0.04, -0.05)),
    rev("Lomography X-Pro Slide 200", dir=0.6, dyes="e6_fuji", cross=1, cast=(0.0, 0.03, -0.04), tsh=(-0.08, 0.04, 0.10), thi=(0.05, 0.10, -0.14)),
    bw("Lomography Earl Grey 100 (B&W)", g=0.62, toe=0.16),
    bw("Lomography Potsdam Kino 100 (B&W)", g=0.70, red=0.9, toe=0.12, sh=0.35),
    bw("Lomography Fantome Kino 8 (B&W)", g=0.95, red=0.7, toe=0.08, sh=0.25),
    bw("Rollei Retro 80S (B&W)", g=0.74, red=1.6, sensR=(660, 30, 25), blue=0.8, toe=0.1, sh=0.3),
    bw("Rollei Infrared 400 (B&W)", g=0.70, red=2.5, sensR=(700, 35, 30), green=0.6, blue=0.12, toe=0.14, sh=0.35),
    bw("Fomapan 100 Classic (B&W)", g=0.66, red=0.85, toe=0.14),
    bw("Fomapan 400 Action (B&W)", g=0.60, red=1.1, toe=0.22, sh=0.5),
    bw("Kentmere Pan 400 (B&W)", g=0.62, red=1.0, toe=0.2, sh=0.45),
    bw("Ilford Ortho Plus 80 (B&W)", g=0.68, red=0.0, toe=0.12, sh=0.35),
    bw("CineStill BwXX (B&W)", g=0.66, red=0.8),
]

PRINTS = [
    None,    # 0 = no print (display curve)
    Print("Kodak Vision 2383", dyes="kodak", gamma=(2.7, 2.7, 2.62), dmax=(4.0, 4.0, 3.9), toe=0.18, sh=0.5),
    Print("Kodak Vision Premier 2393", dyes="premier", gamma=(2.95, 2.9, 2.85), dmax=(4.6, 4.5, 4.4), toe=0.16, sh=0.45),
    Print("Fujifilm Eterna-CP 3513DI", dyes="fuji", gamma=(2.45, 2.45, 2.45), dmax=(3.8, 3.8, 3.8), toe=0.24, sh=0.6, aim=0.92, sensR=(685, 18, 16)),
    Print("Fujifilm 3521XD", dyes="fuji", gamma=(2.8, 2.8, 2.8), dmax=(4.3, 4.35, 4.3), toe=0.18, sh=0.5, sensR=(685, 18, 16)),
    Print("Kodak 2302 B&W Print", kind="bw", gamma=(2.6, 2.6, 2.6), dmax=(4.0, 4.0, 4.0), toe=0.2, sh=0.5),
    Print("Lab Scan - Frontier style", kind="scan", lab=(1.06, 1.02, 1.32, -0.008, 0.010, 0.0)),
    Print("Lab Scan - Noritsu style", kind="scan", lab=(0.98, 0.95, 1.2, 0.010, 0.0, -0.010)),
    Print("Kodak Endura Paper", kind="paper", dyes="paper", gamma=(2.0, 2.0, 1.95), dmin=0.08, dmax=(2.4, 2.4, 2.35), toe=0.2, sh=0.35, view=5000.0, flare=0.002, aim=0.85),
    Print("Fujifilm Crystal Archive Paper", kind="paper", dyes="fuji", gamma=(2.1, 2.1, 2.1), dmin=0.08, dmax=(2.45, 2.45, 2.45), toe=0.18, sh=0.35, view=5000.0, flare=0.002, aim=0.85),
    Print("Ilford Multigrade B&W Paper", kind="bw", gamma=(1.9, 1.9, 1.9), dmin=0.07, dmax=(2.2, 2.2, 2.2), toe=0.16, sh=0.3, view=5000.0, flare=0.002, aim=0.85),
    Print("Slide Projection", dyes="kodak", gamma=(2.4, 2.4, 2.4), toe=0.2, sh=0.5),
]
