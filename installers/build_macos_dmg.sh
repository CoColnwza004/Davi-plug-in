#!/usr/bin/env bash
# Builds DaviFilm-Mac.dmg: open it, double-click "Install DaviFilm.app", type the Mac password, done.
# usage: build_macos_dmg.sh <DaviFilm.ofx.bundle> <dctl_dir> <luts_dir> <powergrade_dir> <out.dmg>
set -euo pipefail
BUNDLE=$1; DCTL=$2; LUTS=$3; PG=$4; OUT=$5
HERE=$(cd "$(dirname "$0")" && pwd)
VER=${DAVIFILM_VERSION:-$(sed -n 's/^project(DaviFilmOFX VERSION \([0-9.]*\).*/\1/p' "$HERE/../ofx/CMakeLists.txt")}
WORK=$(mktemp -d)
STAGE="$WORK/DaviFilm $VER"
mkdir -p "$STAGE"

# 1. installer app (AppleScript applet) with the files to install inside it
APP="$STAGE/Install DaviFilm.app"
sed "s/__VERSION__/$VER/" "$HERE/mac/Install_DaviFilm.applescript" > "$WORK/install.applescript"
osacompile -o "$APP" "$WORK/install.applescript"
RES="$APP/Contents/Resources"
cp "$HERE/mac/install_payload.sh" "$RES/install_payload.sh"
mkdir -p "$RES/payload"
ditto "$BUNDLE" "$RES/payload/DaviFilm.ofx.bundle"
ditto "$DCTL" "$RES/payload/DCTL"
if [ -d "$LUTS" ]; then ditto "$LUTS" "$RES/payload/LUTs"; fi
PL="$APP/Contents/Info.plist"
plutil -replace CFBundleIdentifier -string com.davifilm.installer "$PL"
plutil -replace CFBundleShortVersionString -string "$VER" "$PL"
plutil -replace CFBundleName -string "Install DaviFilm" "$PL"
find "$STAGE" -name '.DS_Store' -delete
# ad-hoc signature (Apple Silicon will not run an unsigned app)
codesign --force --deep --sign - "$APP"
codesign --verify --deep --strict "$APP"

# 2. extras next to the app
ditto "$PG" "$STAGE/PowerGrade"
cat > "$STAGE/อ่านก่อน - วิธีติดตั้ง.txt" <<TXT
DaviFilm $VER สำหรับ macOS

1. ปิด DaVinci Resolve
2. ดับเบิลคลิก "Install DaviFilm"
3. ใส่รหัสผ่านเครื่อง -> ขึ้นว่า "ติดตั้งเสร็จแล้ว" = เสร็จ
   (ลงให้ครบ: ปลั๊กอิน OFX + DCTL + LUT)

ถ้า Mac ขึ้นว่าเปิดไม่ได้ / ไม่ทราบผู้พัฒนา:
  System Settings -> Privacy & Security -> เลื่อนลงล่าง -> กด "Open Anyway"
  แล้วดับเบิลคลิก "Install DaviFilm" อีกครั้ง

หลังติดตั้ง: เปิด Resolve -> หน้า Color -> Effects -> หมวด "DaviFilm"
PowerGrade: ดูในโฟลเดอร์ PowerGrade (README.md)

ถอนการติดตั้ง: ลบ /Library/OFX/Plugins/DaviFilm.ofx.bundle
และ /Library/Application Support/Blackmagic Design/DaVinci Resolve/LUT/DaviFilm
TXT

# 3. compressed disk image (hdiutil is sometimes busy on CI: retry)
rm -f "$OUT"
for i in 1 2 3 4; do
  if hdiutil create -volname "DaviFilm $VER" -srcfolder "$STAGE" -fs HFS+ -format UDZO -ov "$OUT"; then break; fi
  [ "$i" = 4 ] && exit 1
  sleep 5
done
rm -rf "$WORK"
echo "built $OUT"
