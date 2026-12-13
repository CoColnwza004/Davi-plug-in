#!/usr/bin/env python3
"""
DaviFilm DCTL test harness.

Translates a .dctl file into C++ (using ofx/src/dctl_compat.h), compiles it and
runs it over a PFM image - so the DCTLs can be syntax-checked and their output
inspected without DaVinci Resolve.  Also lints the DCTL sources for things that
break Resolve's OpenCL / Metal back-ends (missing 'f' suffix, overloading).

usage:
  dctl_harness.py lint
  dctl_harness.py run FILE.dctl IN.pfm OUT.pfm [param=value ...]
"""
import os, re, subprocess, sys, tempfile, hashlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DCTL_DIR = os.path.join(ROOT, "dctl", "DaviFilm")
COMPAT = os.path.join(ROOT, "ofx", "src")
BUILD = os.path.join(tempfile.gettempdir(), "davifilm_dctl_build")

UI_RE = re.compile(r"^\s*DEFINE_UI_PARAMS\((.*)\)\s*$", re.M)


def split_top(s):
    """split by commas that are not inside { }"""
    out, depth, cur = [], 0, ""
    for ch in s:
        if ch == "{": depth += 1
        if ch == "}": depth -= 1
        if ch == "," and depth == 0:
            out.append(cur.strip()); cur = ""
        else:
            cur += ch
    out.append(cur.strip())
    return out


def parse_params(src):
    params = []
    for m in UI_RE.finditer(src):
        a = split_top(m.group(1))
        name, label, kind = a[0], a[1], a[2]
        p = {"name": name, "label": label, "kind": kind, "default": a[3]}
        if kind == "DCTLUI_COMBO_BOX":
            p["enums"] = [e.strip() for e in a[4].strip("{} ").split(",")]
            p["labels"] = [e.strip() for e in a[5].strip("{} ").split(",")]
            assert len(p["enums"]) == len(p["labels"]), f"combo {name}: enum/label count mismatch"
        elif kind in ("DCTLUI_SLIDER_FLOAT", "DCTLUI_SLIDER_INT"):
            p["min"], p["max"], p["step"] = a[4], a[5], a[6]
            assert float(p["min"]) <= float(p["default"]) <= float(p["max"]), f"{name}: default outside range"
        params.append(p)
    return params


def to_cpp(path, overrides):
    src = open(path).read()
    params = parse_params(src)
    decl = ['#include "dctl_compat.h"', "#include <cstdio>", "#include <vector>", "#include <cstring>"]
    for p in params:
        v = overrides.get(p["name"], p["default"])
        if p["kind"] == "DCTLUI_COMBO_BOX":
            decl.append("enum { " + ", ".join(p["enums"]) + " };")
            if v in p["enums"]: v = str(p["enums"].index(v))
            decl.append(f"static int {p['name']} = {int(v)};")
        elif p["kind"] in ("DCTLUI_SLIDER_INT", "DCTLUI_CHECK_BOX"):
            decl.append(f"static int {p['name']} = {int(float(v))};")
        else:
            decl.append(f"static float {p['name']} = {float(v)}f;")
    body = UI_RE.sub("", src)
    textured = "__TEXTURE__" in body
    if textured:
        call = "transform(W, H, x, y, tr, tg, tb)"
    else:
        call = "transform(W, H, x, y, img[i*3], img[i*3+1], img[i*3+2])"
    main = f"""
static bool readPFM(const char* fn, std::vector<float>& d, int& w, int& h) {{
  FILE* f = fopen(fn, "rb"); if (!f) return false; char t[3] = {{0}}; float s;
  if (fscanf(f, "%2s %d %d %f", t, &w, &h, &s) != 4) return false; fgetc(f);
  d.resize((size_t)w * h * 3); std::vector<float> row((size_t)w * 3);
  for (int y = h - 1; y >= 0; y--) {{ if (fread(row.data(), 4, row.size(), f) != row.size()) return false;
    memcpy(&d[(size_t)y * w * 3], row.data(), row.size() * 4); }}
  fclose(f); return true; }}
static void writePFM(const char* fn, const std::vector<float>& d, int w, int h) {{
  FILE* f = fopen(fn, "wb"); fprintf(f, "PF\\n%d %d\\n-1.0\\n", w, h);
  for (int y = h - 1; y >= 0; y--) fwrite(&d[(size_t)y * w * 3], 4, (size_t)w * 3, f); fclose(f); }}
int main(int argc, char** argv) {{
  std::vector<float> img; int W, H; if (!readPFM(argv[1], img, W, H)) {{ fprintf(stderr, "bad pfm\\n"); return 1; }}
  DFTex tr{{img.data(), W, H, 0}}, tg{{img.data(), W, H, 1}}, tb{{img.data(), W, H, 2}}; (void)tr; (void)tg; (void)tb;
  std::vector<float> out(img.size());
  #pragma omp parallel for schedule(dynamic, 8)
  for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {{ size_t i = (size_t)y * W + x;
    float3 c = {call}; out[i*3] = c.x; out[i*3+1] = c.y; out[i*3+2] = c.z; }}
  writePFM(argv[2], out, W, H); return 0; }}
"""
    return "\n".join(decl) + "\n#line 1 \"" + os.path.basename(path) + "\"\n" + body + main


def compile_run(path, inp, outp, overrides):
    os.makedirs(BUILD, exist_ok=True)
    code = to_cpp(path, overrides)
    key = hashlib.sha1((code + open(os.path.join(DCTL_DIR, "DaviFilm_Core.h")).read()).encode()).hexdigest()[:16]
    cpp = os.path.join(BUILD, f"{key}.cpp"); exe = os.path.join(BUILD, key)
    if not os.path.exists(exe):
        open(cpp, "w").write(code)
        omp = ["-Wno-unknown-pragmas"] if sys.platform == "darwin" else ["-fopenmp"]   # Apple clang: no OpenMP
        cmd = [os.environ.get("CXX", "g++"), "-std=c++14", "-O2"] + omp + ["-Wall", "-Wextra", "-Wno-unused-parameter",
               "-Wno-unused-function", "-Werror", "-Wshadow", "-I", COMPAT, "-I", DCTL_DIR, cpp, "-o", exe]
        r = subprocess.run(cmd, capture_output=True, text=True)
        if r.returncode:
            sys.stderr.write(r.stderr); sys.exit(f"compile failed: {path}")
    subprocess.run([exe, inp, outp], check=True)


def lint():
    bad = 0
    names = {}
    for fn in sorted(os.listdir(DCTL_DIR)):
        if not (fn.endswith(".dctl") or fn.endswith(".h")): continue
        src = open(os.path.join(DCTL_DIR, fn)).read()
        if fn.endswith(".dctl"):
            params = parse_params(src)
            enums = [e for p in params if p["kind"] == "DCTLUI_COMBO_BOX" for e in p["enums"]]
            if len(enums) != len(set(enums)):
                print(f"{fn}: duplicate combo enum names"); bad += 1
            for p in params:
                for lab in [p["label"]] + p.get("labels", []):
                    if re.search(r"[(),%+/\"]", lab):
                        print(f"{fn}: risky character in label '{lab}'"); bad += 1
        for ln, line in enumerate(src.splitlines(), 1):
            code = line.split("//")[0]
            if "DEFINE_UI_PARAMS" in code or code.strip().startswith("#"): continue
            for m in re.finditer(r"(?<![\w.])(\d+\.\d*|\.\d+)(e[-+]?\d+)?(?![\w.])", code):
                print(f"{fn}:{ln}: float literal without f suffix: {m.group(0)}"); bad += 1
            if re.search(r"\bdouble\b", code):
                print(f"{fn}:{ln}: double type"); bad += 1
            m = re.match(r"\s*__DEVICE__\s+\w+\s+(\w+)\s*\(", code)
            if m:
                n = m.group(1)
                if fn.endswith(".h") and n in names:
                    print(f"{fn}:{ln}: function {n} defined twice (overloading breaks OpenCL)"); bad += 1
                names[n] = fn
            if re.search(r"\b(float3|float2)\s+\w+\s*[+\-*/]=", code) or re.search(r"\.\w+\s*[+\-*/]=", code):
                pass
    print("lint:", "OK" if not bad else f"{bad} problem(s)")
    return bad


if __name__ == "__main__":
    if len(sys.argv) >= 2 and sys.argv[1] == "lint":
        sys.exit(1 if lint() else 0)
    if len(sys.argv) >= 5 and sys.argv[1] == "run":
        ov = dict(a.split("=", 1) for a in sys.argv[5:])
        compile_run(os.path.abspath(sys.argv[2]), sys.argv[3], sys.argv[4], ov)
        sys.exit(0)
    print(__doc__); sys.exit(2)
