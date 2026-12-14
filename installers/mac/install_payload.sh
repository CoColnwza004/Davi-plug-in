#!/bin/bash
# Runs as root (from "Install DaviFilm.app" or the CI test).
# usage: install_payload.sh <payload_dir>   (payload_dir holds DaviFilm.ofx.bundle, DCTL/, LUTs/)
set -euo pipefail
P=${1%/}
OFX="/Library/OFX/Plugins"
LUT="/Library/Application Support/Blackmagic Design/DaVinci Resolve/LUT/DaviFilm"
test -f "$P/DaviFilm.ofx.bundle/Contents/MacOS/DaviFilm.ofx" || { echo "payload missing: $P" >&2; exit 2; }
mkdir -p "$OFX"
rm -rf "$OFX/DaviFilm.ofx.bundle" "$LUT"
ditto "$P/DaviFilm.ofx.bundle" "$OFX/DaviFilm.ofx.bundle"
mkdir -p "$LUT"
ditto "$P/DCTL" "$LUT"
if [ -d "$P/LUTs" ]; then ditto "$P/LUTs" "$LUT/LUTs"; fi
# files copied out of a downloaded .dmg carry the quarantine flag: drop it so Resolve loads the plug-in
xattr -dr com.apple.quarantine "$OFX/DaviFilm.ofx.bundle" "$LUT" 2>/dev/null || true
chown -R root:wheel "$OFX/DaviFilm.ofx.bundle" "$LUT"
chmod -R u+rwX,go+rX,go-w "$OFX/DaviFilm.ofx.bundle" "$LUT"
test -f "$OFX/DaviFilm.ofx.bundle/Contents/MacOS/DaviFilm.ofx"
echo "installed"
