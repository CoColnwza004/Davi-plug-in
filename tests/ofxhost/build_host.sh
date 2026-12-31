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
# the render action also carries the Metal queue when the host runs in Metal mode (host_metal.h)
mkdir -p "$OUT/sdk" && cp "$SDK"/HostSupport/src/*.cpp "$OUT/sdk/"
python3 - "$OUT/sdk/ofxhImageEffect.cpp" <<'PY'
import sys
s = open(sys.argv[1]).read()
a = "          { kOfxImageEffectPropRenderQualityDraft, Property::eInt, 1, true, \"0\" },\n          Property::propSpecEnd"
i = s.index("OfxStatus Instance::renderAction(")
j = s.index(a, i)
s = s[:j] + a.replace("          Property::propSpecEnd",
    "          { kOfxImageEffectPropMetalEnabled, Property::eInt, 1, true, \"0\" },\n"
    "          { kOfxImageEffectPropMetalCommandQueue, Property::ePointer, 1, true, 0 },\n          Property::propSpecEnd") + s[j + len(a):]
b = "inArgs.setIntProperty(kOfxImageEffectPropRenderQualityDraft,draftRender);"
j = s.index(b, i) + len(b)
s = s[:j] + ("\n        if (hostMetalQueue()) { inArgs.setIntProperty(kOfxImageEffectPropMetalEnabled, 1);"
             " inArgs.setPointerProperty(kOfxImageEffectPropMetalCommandQueue, hostMetalQueue()); }") + s[j:]
open(sys.argv[1], "w").write('#include "ofxGPURender.h"\n#include "host_metal.h"\n' + s)
PY
CXX=${CXX:-g++}
FLAGS="-std=c++11 -O1 -w -include cstring -include cstdio -I$HERE -I$OUT/src -I$SDK/include -I$SDK/HostSupport/include"
SRCS="$OUT/sdk/*.cpp $OUT/src/*.cpp $HERE/hostDemoClipInstance.cpp $HERE/params.cpp $HERE/main.cpp"
if [ "$(uname)" = Darwin ]; then
  $CXX -std=c++11 -O1 -fobjc-arc -I"$HERE" -c "$HERE/host_metal.mm" -o "$OUT/host_metal.o"
  GPU="$OUT/host_metal.o -framework Metal -framework Foundation"
else
  GPU=$HERE/host_metal_none.cpp
fi
$CXX $FLAGS $SRCS $GPU -o "$OUT/ofxtesthost" -lexpat -ldl
echo "built $OUT/ofxtesthost"
