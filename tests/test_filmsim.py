#!/usr/bin/env python3
"""Checks that the C film model (dctl/DaviFilm/DaviFilm_Film.h + DaviFilm_FilmData.h) computes the same as
the reference model (tools/filmsim), that the generated tables are up to date, and some film behaviour:
greys stay neutral, every stock / print / process gives finite colour, exposure is monotonic.
usage: test_filmsim.py [path/to/filmsim_cli]   (built from tests/filmsim_cli.cpp when not given)"""
import os, subprocess, sys, tempfile
import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools", "filmsim"))
import filmsim as F
import stocks as L

np.seterr(all="ignore")
FAIL = []


def check(cond, msg):
    if not cond:
        FAIL.append(msg)
        print("FAIL", msg)


def cli():
    if len(sys.argv) > 1:
        return sys.argv[1]
    exe = os.path.join(tempfile.gettempdir(), "davifilm_filmsim_cli")
    subprocess.check_call([os.environ.get("CXX", "c++"), "-std=c++14", "-O2", "-I" + os.path.join(ROOT, "ofx", "src"),
                           "-I" + os.path.join(ROOT, "dctl", "DaviFilm"), os.path.join(ROOT, "tests", "filmsim_cli.cpp"),
                           "-o", exe])
    return exe


EXE = cli()


def run(args, data):
    out = subprocess.run([EXE] + [str(a) for a in args], input=np.asarray(data, np.float32).tobytes(),
                         stdout=subprocess.PIPE, check=True).stdout
    return np.frombuffer(out, np.float32).reshape(-1, 3).astype(float)


# 1. generated tables are current
tmp = os.path.join(tempfile.gettempdir(), "davifilm_filmdata_check.h")
subprocess.check_call([sys.executable, os.path.join(ROOT, "tools", "filmsim", "gen_film_data.py"), tmp],
                      stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
check(open(tmp).read() == open(os.path.join(ROOT, "dctl", "DaviFilm", "DaviFilm_FilmData.h")).read(),
      "DaviFilm_FilmData.h is out of date: run tools/filmsim/gen_film_data.py")

# 2. C == reference, every stock (negative stage) and every print with a few stocks / processes
rng = np.random.default_rng(3)
lin = np.concatenate([0.18 * 2.0 ** rng.uniform(-7, 6, (300, 3)),
                      np.repeat(0.18 * 2.0 ** np.linspace(-8, 7, 31)[:, None], 3, 1)])
worst = 0.0
for sid, st in enumerate(L.STOCKS):
    for proc, amt in ((0, 1.0), (2, 1.0), (6, 0.7), (8, 1.0), (9, 1.0)):
        ref = F.render(st, None, lin, proc, amt, 1.1, 0.9, 0.2)
        c = run(["neg", sid, proc, amt, 1.1, 0.9, 0.2, 0], lin)
        err = np.abs(np.log2(np.maximum(c, 1e-9) / np.maximum(ref, 1e-9))).max()
        worst = max(worst, err)
        check(err < 2e-3, "negative %d %s proc %d: C vs reference %.2e stops" % (sid, st.name, proc, err))
print("negative stage: worst C vs reference %.1e stops" % worst)

worst = 0.0
for pid, pr in enumerate(L.PRINTS):
    if pr is None:
        continue
    for sid in (0, 13, 17, 32, 24, 8, 41):
        for proc in (0, 6):
            pp = F.Prepared(L.STOCKS[sid], proc, 1.0, 1.0)
            v = F.render(L.STOCKS[sid], None, lin, proc)
            kw = dict(lights=(3, -2, 1), pexpo=0.2, pcon=1.05, black=0.3, roll=0.5, flash=0.1, psilver=0.2)
            ref = F.render_print(pp, pr, v, mono=L.STOCKS[sid].kind == F.KIND_BW, **kw)
            c = run(["print", sid, proc, 1.0, 1.0, pid, 3, -2, 1, 0.2, 1.05, 0.3, 0.5, 0.1, 0.2,
                     1 if L.STOCKS[sid].kind == F.KIND_BW else 0], v)
            err = np.abs(c - ref).max() / 1.0
            worst = max(worst, err)
            check(err < 2e-3 and np.isfinite(c).all(), "print %d %s with stock %d proc %d: max diff %.2e" % (pid, pr.name, sid, proc, err))
print("print stage: worst C vs reference %.1e" % worst)

# 3. behaviour: greys neutral through the standard print, monotonic, finite everywhere
g = np.repeat(0.18 * 2.0 ** np.linspace(-6, 5, 23)[:, None], 3, 1)
for sid, st in enumerate(L.STOCKS):
    v = run(["neg", sid, 0, 1, 1, 1, 0, 0], g)
    o = run(["print", sid, 0, 1, 1, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0], v)
    Y = o @ np.array([0.27411851, 0.87363190, -0.14775041])
    check(np.all(np.diff(Y) > -1e-6), "stock %d %s: grey scale not monotonic" % (sid, st.name))
    mid = o[len(g) * 6 // 11]
    if np.any(st.cast != 0):            # stocks with a built-in colour cast (redscale, vintage): cast goes the right way
        got = np.log2(mid / mid.mean())
        check(np.dot(got - got.mean(), st.cast - st.cast.mean()) > 0, "stock %d %s: cast goes the wrong way %s" % (sid, st.name, mid))
    else:
        check(np.abs(np.log2(mid / mid.mean())).max() < 0.03, "stock %d %s: 18%% grey not neutral %s" % (sid, st.name, mid))
for pid in range(1, len(L.PRINTS)):
    for proc in range(10):
        v = run(["neg", 13, proc, 1, 1, 1, 0, 0], lin)
        o = run(["print", 13, proc, 1, 1, pid, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0], v)
        check(np.isfinite(o).all() and o.min() > -1e-3, "print %d process %d: bad values" % (pid, proc))

print("\nALL PASSED" if not FAIL else "\n%d FAILED" % len(FAIL))
sys.exit(1 if FAIL else 0)
