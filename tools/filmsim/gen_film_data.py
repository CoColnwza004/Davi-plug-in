#!/usr/bin/env python3
"""Writes dctl/DaviFilm/DaviFilm_FilmData.h (tables of the physical film model) from filmsim.py + stocks.py.
usage: gen_film_data.py [out.h]"""
import os, sys
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import filmsim as F
import stocks as L

OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, "..", "..", "dctl", "DaviFilm", "DaviFilm_FilmData.h")
STK_STRIDE = 72
PRT_STRIDE = 20


def arr(name, values, per_line=8):
    v = np.asarray(values, np.float64).ravel()
    assert np.isfinite(v).all(), name
    lines = []
    for i in range(0, len(v), per_line):
        lines.append("    " + ", ".join(fmt(x) for x in v[i:i + per_line]))
    return "__CONSTANT__ float %s[%d] = {\n%s\n};\n" % (name, len(v), ",\n".join(lines))


def fmt(x):
    if abs(x) < 1e-12:
        return "0.0f"
    s = "%.7g" % x
    if "e" not in s and "." not in s:
        s += ".0"
    return s + "f"


def stock_row(s):
    r = np.zeros(STK_STRIDE)
    r[0:9] = [s.kind, s.dyes, s.mask, s.enc, s.silver, s.cross, s.toe, s.sh, s.dir]
    r[9:18] = s.M.ravel()
    r[18:21] = s.gamma; r[21:24] = s.dmin; r[24:27] = s.dmid; r[27:30] = s.dmax
    r[30:39] = s.P.ravel()
    r[39:48] = s.Ainv.ravel(); r[48:51] = s.Abase
    r[51:60] = s.AinvX.ravel(); r[60:63] = s.AbaseX
    r[63:66] = s.tsh; r[66:69] = s.thi; r[69:72] = s.cast
    return r


def print_row(p):
    r = np.zeros(PRT_STRIDE)
    if p is None:
        return r
    r[0:6] = [p.kind, p.dmin, p.toe, p.sh, p.aim, p.flare]
    r[6:9] = p.gamma; r[9:12] = p.dmax; r[12:18] = p.lab
    return r


def main():
    nd = len(F.NEG_DYES)
    main_ = np.stack([d.main for _, d in F.NEG_DYES])
    side = np.stack([d.side for _, d in F.NEG_DYES])
    revK = np.stack([F.rev_view(i)[0] for i in range(nd)])
    revT = np.stack([F.rev_view(i)[1] for i in range(nd)])
    prints = L.PRINTS
    z3 = np.zeros((3, F.N)); zt = np.zeros((len(F.DV_GRID), 3))
    PW = np.stack([p.W if p is not None else z3 for p in prints])
    PD = np.stack([p.dyes if p is not None else z3 for p in prints])
    PK = np.stack([p.K if p is not None else z3 for p in prints])
    PT = np.stack([p.ntab if p is not None else zt for p in prints])
    out = []
    out.append("// =============================================================================\n"
               "//  DaviFilm_FilmData.h  -  tables of the physical film model (GENERATED, do not edit)\n"
               "//  source: tools/filmsim/filmsim.py + stocks.py  ->  tools/filmsim/gen_film_data.py\n"
               "//  wavelengths 380..730 nm every 10 nm; neutral tables every %.2f visual density\n"
               "// =============================================================================\n" % F.DV_STEP)
    out.append("#define DF_FS_NWL %d\n#define DF_FS_NDV %d\n#define DF_FS_DVSTEP %sf\n#define DF_FS_NSTOCK %d\n"
               "#define DF_FS_NPRINT %d\n#define DF_FS_NDYE %d\n#define DF_FS_STK %d\n#define DF_FS_PRT %d\n\n"
               % (F.N, len(F.DV_GRID), repr(F.DV_STEP), len(L.STOCKS), len(prints), nd, STK_STRIDE, PRT_STRIDE))
    out.append("// stocks: kind dyes mask enc silver cross toe sh dir | M[9] | gamma dmin dmid dmax | DIR mix[9] |"
               " Ainv[9] Abase[3] | AinvX[9] AbaseX[3] | shadow tint[3] highlight tint[3]\n")
    out.append(arr("DF_FS_STOCK", np.stack([stock_row(s) for s in L.STOCKS])))
    out.append("// prints: kind dmin toe sh aim flare | gamma[3] | dmax[3] | scan: contrast sat curve balance[3]\n")
    out.append(arr("DF_FS_PRINT", np.stack([print_row(p) for p in prints])))
    out.append(arr("DF_FS_DYE_MAIN", main_))
    out.append(arr("DF_FS_DYE_SIDE", side))
    out.append(arr("DF_FS_REV_K", revK))
    out.append(arr("DF_FS_REV_TAB", revT))
    out.append(arr("DF_FS_PRINT_W", PW))
    out.append(arr("DF_FS_PRINT_DYE", PD))
    out.append(arr("DF_FS_PRINT_K", PK))
    out.append(arr("DF_FS_PRINT_TAB", PT))
    out.append(arr("DF_FS_SCAN_W", F.SCAN_W))
    with open(OUT, "w") as f:
        f.write("".join(out))
    print("wrote", OUT, sum(len(x) for x in out) // 1024, "KB")


if __name__ == "__main__":
    main()
