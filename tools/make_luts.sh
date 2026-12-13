#!/usr/bin/env bash
# Builds tools/make_luts.cpp and regenerates every .cube in luts/
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
BIN=${TMPDIR:-/tmp}/davifilm_make_luts
${CXX:-g++} -std=c++14 -O2 -I"$ROOT/ofx/src" -I"$ROOT/dctl/DaviFilm" "$ROOT/tools/make_luts.cpp" -o "$BIN"
for d in 1_Camera_to_Rec709 2_Film_Looks_DWG_DI 3_Output_DWG_DI_to_Display 4_Complete_Looks_DWG_DI_to_Rec709; do mkdir -p "$ROOT/luts/$d"; done
"$BIN" "$ROOT/luts"
