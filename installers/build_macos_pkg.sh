#!/usr/bin/env bash
# Builds DaviFilm-Mac-Installer.pkg (double-click macOS installer)
# usage: build_macos_pkg.sh <DaviFilm.ofx.bundle> <dctl_dir> <luts_dir> <out.pkg>
set -euo pipefail
BUNDLE=$1; DCTL=$2; LUTS=$3; OUT=$4
ROOT=$(mktemp -d)
mkdir -p "$ROOT/Library/OFX/Plugins"
cp -R "$BUNDLE" "$ROOT/Library/OFX/Plugins/"
L="$ROOT/Library/Application Support/Blackmagic Design/DaVinci Resolve/LUT/DaviFilm"
mkdir -p "$L"
cp -R "$DCTL"/. "$L/"
[ -d "$LUTS" ] && cp -R "$LUTS" "$L/LUTs"
find "$ROOT" -name '.DS_Store' -delete
SCRIPTS=$(mktemp -d)
cat > "$SCRIPTS/preinstall" <<'PRE'
#!/bin/sh
rm -rf "/Library/OFX/Plugins/DaviFilm.ofx.bundle"
rm -rf "/Library/Application Support/Blackmagic Design/DaVinci Resolve/LUT/DaviFilm"
exit 0
PRE
chmod +x "$SCRIPTS/preinstall"
pkgbuild --root "$ROOT" --scripts "$SCRIPTS" --identifier com.davifilm.installer \
         --version "${DAVIFILM_VERSION:-1.0.0}" --install-location / "$OUT"
echo "built $OUT"
