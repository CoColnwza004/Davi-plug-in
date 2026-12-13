#!/usr/bin/env bash
# Builds the DaviFilm OFX test host from the OpenFX SDK HostSupport library.
# usage: build_host.sh <openfx_sdk_dir> <build_dir>     (needs libexpat)
set -euo pipefail
SDK=$1; OUT=$2; HERE=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$OUT/src"
EX=$SDK/HostSupport/examples
cp "$EX/hostDemoEffectInstance.cpp" "$EX/hostDemoHostDescriptor.cpp" "$EX/hostDemoEffectInstance.h" \
   "$EX/hostDemoHostDescriptor.h" "$EX/hostDemoParamInstance.h" "$OUT/src/"
# keep the SDK's param classes except Integer/Double/Boolean/Choice, which get real values (params.cpp)
python3 - "$EX/hostDemoParamInstance.cpp" "$OUT/src/hostDemoParamInstance.cpp" <<'PY'
import re, sys
s = open(sys.argv[1]).read()
start = s.index("MyIntegerInstance::MyIntegerInstance")
end = s.index("MyRGBAInstance::MyRGBAInstance")
open(sys.argv[2], "w").write(s[:start] + "\n" + s[end:])
PY
CXX=${CXX:-g++}
FLAGS="-std=c++11 -O1 -w -include cstring -include cstdio -I$HERE -I$OUT/src -I$SDK/include -I$SDK/HostSupport/include"
SRCS="$SDK/HostSupport/src/*.cpp $OUT/src/*.cpp $HERE/hostDemoClipInstance.cpp $HERE/params.cpp $HERE/main.cpp"
$CXX $FLAGS $SRCS -o "$OUT/ofxtesthost" -lexpat -ldl
echo "built $OUT/ofxtesthost"
