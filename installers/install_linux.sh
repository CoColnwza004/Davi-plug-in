#!/usr/bin/env bash
# DaviFilm installer for Linux:   bash install_linux.sh
set -e
SRC=$(cd "$(dirname "$0")" && pwd)
OFXDIR=/usr/OFX/Plugins
LUTDIR=/opt/resolve/LUT/DaviFilm
[ -d "$SRC/OFX/DaviFilm.ofx.bundle" ] || { echo "Extract the zip first and run this script from the extracted folder."; exit 1; }
echo "[1/2] OFX plug-in -> $OFXDIR"
sudo mkdir -p "$OFXDIR"
sudo rm -rf "$OFXDIR/DaviFilm.ofx.bundle"
sudo cp -r "$SRC/OFX/DaviFilm.ofx.bundle" "$OFXDIR/"
echo "[2/2] DCTL + LUTs -> $LUTDIR"
sudo rm -rf "$LUTDIR"
sudo mkdir -p "$LUTDIR"
sudo cp -r "$SRC/DCTL_DaviFilm/." "$LUTDIR/"
[ -d "$SRC/LUTs" ] && sudo cp -r "$SRC/LUTs" "$LUTDIR/LUTs"
echo "Done. Restart DaVinci Resolve -> Color page -> Effects -> DaviFilm"
