#!/usr/bin/env bash
#
# Build the GM168SEC-patched libfprint as a .deb on Debian/Ubuntu (>= 22.04,
# where OpenCV >= 4.4 provides SIFT in the main features2d module).
#
# Run from the repository root:
#
#     sudo apt-get build-dep -y libfprint      # or install the Build-Depends
#     ./build-deb.sh
#
# It produces ../libfprint-goodix-gm168sec_*_<arch>.deb, installable with:
#
#     sudo apt-get install ./libfprint-goodix-gm168sec_*.deb
#
# The package Provides/Replaces libfprint-2-2, libfprint-2-dev and
# gir1.2-fprint-2.0, so fprintd and other consumers keep working. After
# installing, enrol as documented in the README, then log in with the sensor.
set -euo pipefail

VER=1.94.100                       # upstream libfprint tag this tracks
REPO="$(cd "$(dirname "$0")" && pwd)"
WORK="${WORK:-$REPO/.deb-build}"
SRC="$WORK/libfprint-goodix-gm168sec-$VER+gm168sec"

echo ">> assembling patched source tree in $SRC"
rm -rf "$WORK"
mkdir -p "$SRC"

if [ -d "$WORK/libfprint.git" ]; then
  git -C "$WORK/libfprint.git" fetch --tags --depth 1 origin "v$VER"
else
  git clone --branch "v$VER" --depth 1 \
    https://gitlab.freedesktop.org/libfprint/libfprint.git "$WORK/libfprint.git"
fi
git -C "$WORK/libfprint.git" archive "v$VER" | tar -x -C "$SRC"

echo ">> applying downstream patches"
patch -d "$SRC" -Np1 < "$REPO/0001-goodixgm168-capture-driver.patch"
patch -d "$SRC" -Np1 < "$REPO/0002-goodixgm168sigfm-matching-driver.patch"

echo ">> installing debian/ packaging"
cp -a "$REPO/debian" "$SRC/debian"
# debian/rules installs the tuning drop-in and gm168-setup from extras/.
cp -a "$REPO/extras" "$SRC/extras"

echo ">> building the .deb (binary only)"
( cd "$SRC" && dpkg-buildpackage -b -us -uc )

echo ">> done. Packages:"
ls -1 "$WORK"/*.deb
cp -v "$WORK"/*.deb "$REPO/" 2>/dev/null || true
