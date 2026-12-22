#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Thu Tran (TMT Electronic)
# Regenerates a DMG window's Finder layout (DS_Store).
#
#   tools/dmg/make-ds-store.sh            → assets/dmg/DS_Store, volume "TMT Utilities"
#   tools/dmg/make-ds-store.sh <module>   → assets/dmg/<module>/DS_Store, volume "TMT <Module>",
#                                           background assets/dmg/<module>/background.tiff
#
# DS_Store finds its background through the volume name, so each product with its own volume
# name needs its own layout (cmake/release.cmake pairs them). Finder records the disk image the
# layout was made in, so the image is built at a neutral path (/tmp/tmt-dmg) that holds no user
# name. Geometry must match assets/dmg/make_background.m (660x460 background). First run asks
# for permission to let the terminal control Finder (System Settings > Privacy > Automation).
set -eu

repo=$(cd "$(dirname "$0")/../.." && pwd)
work=/tmp/tmt-dmg

if [ $# -eq 0 ]; then
  name="Utilities"
  assets="$repo/assets/dmg"
  # Every product name (prod + Beta) gets a position in the shared layout.
  # Keep in sync with TMT_ALL_MODULES in cmake/products.cmake.
  names="Utilities Pulse Clip Snap Rec Mic Cam Wave Sweep Term Break Cal"
else
  # Only known modules (TMT_ALL_MODULES): the id becomes a path and a volume name.
  case "$1" in
    pulse|clip|snap|rec|mic|cam|wave|sweep|term|break|cal) ;;
    *) echo "unknown module: $1" >&2; exit 2 ;;
  esac
  first=$(printf '%s' "$1" | cut -c1 | tr '[:lower:]' '[:upper:]')
  name="$first$(printf '%s' "$1" | cut -c2-)"
  assets="$repo/assets/dmg/$1"
  names="$name"
fi
volname="TMT $name"
volume="/Volumes/$volname"
image="$work/$volname.dmg"
background="$assets/background.tiff"
[ -f "$background" ] || background="$repo/assets/dmg/background.tiff"

if [ -e "$volume" ]; then
  echo "\"$volume\" is already mounted; eject it first." >&2
  exit 1
fi

rm -rf "$work"
trap 'hdiutil detach "$volume" -quiet >/dev/null 2>&1 || true; rm -rf "$work"' EXIT
mkdir -p "$work/src/.background" "$assets"
# Empty folders stand in for the bundle names so each gets a stored position.
for n in $names; do
  mkdir "$work/src/TMT $n.app" "$work/src/TMT $n Beta.app"
done
ln -s /Applications "$work/src/Applications"
cp "$background" "$work/src/.background/background.tiff"

hdiutil create -volname "$volname" -fs HFS+ -srcfolder "$work/src" -format UDRW -ov "$image" >/dev/null
hdiutil attach -readwrite -noverify -noautoopen "$image" >/dev/null

osascript - "$volname" <<'APPLESCRIPT'
on run argv
  set volname to item 1 of argv
  tell application "Finder"
    -- A freshly attached image can take a moment to show up in Finder.
    repeat 20 times
      if exists disk volname then exit repeat
      delay 0.5
    end repeat
    if not (exists disk volname) then error "volume " & volname & " did not appear in Finder"
    tell disk volname
      open
      set current view of container window to icon view
      set toolbar visible of container window to false
      set statusbar visible of container window to false
      set bounds of container window to {200, 120, 860, 608}
      set opts to icon view options of container window
      set arrangement of opts to not arranged
      set icon size of opts to 128
      set background picture of opts to file ".background:background.tiff"
      repeat with f in (every item of container window whose name ends with ".app")
        set position of f to {170, 200}
      end repeat
      set position of item "Applications" of container window to {490, 200}
      close
      open
      update without registering applications
      delay 2
      close
    end tell
  end tell
end run
APPLESCRIPT

# Finder writes .DS_Store asynchronously.
i=0
while [ ! -s "$volume/.DS_Store" ] && [ $i -lt 20 ]; do
  sleep 0.5
  i=$((i + 1))
done
sync
cp "$volume/.DS_Store" "$assets/DS_Store"
echo "Updated ${assets#$repo/}/DS_Store"
