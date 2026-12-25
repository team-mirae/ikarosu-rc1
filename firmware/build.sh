#!/usr/bin/env bash
# Build the ikarosu-rc1 clean-room firmware (firmware/) in the ikarosu-toolchain Docker image, as ikarosu does.
#
#   firmware/build.sh
#
# Output (firmware/build/): ikarosu-rc1.elf/.bin/.map and ikarosu-rc1-<version>-c1hj.rfb, the container Topre's
# updater installs (docs/spec/updater-handoff.md), packed by tools/pack_rfb.py with model tag C1HJ#### and the
# Topre version A0.0B (0A 00 00 0B, REENGINEER.md "Version A0.0n").
# RC1_VIAL=0 firmware/build.sh leaves Vial out (usb.md 5: the NKRO image of 0.2.0's shape); RC1_NKRO=0 RC1_VIAL=0
# builds the stock-descriptor variant (keys on interface 0 only).
#
# Nothing here talks to a keyboard. Installing the .rfb is a separate step that needs the user's OK (CLAUDE.md).
set -euo pipefail
FW="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

# firmware/VERSION (semantic version, bumped by hand per release), then the commit: 0.1.0-abc1234, or 0.1.0-dev.
SEMVER="$(tr -d ' \n' < "$FW/VERSION")"
[[ "$SEMVER" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "firmware/VERSION must be x.y.z, not '$SEMVER'" >&2; exit 1; }
if HASH="$(git -C "$FW" rev-parse --short=7 HEAD 2>/dev/null)"; then
  VERSION="$SEMVER-$HASH"
  git -C "$FW" diff --quiet HEAD -- . 2>/dev/null || VERSION="$VERSION-dirty"
else
  VERSION="$SEMVER-dev"
fi
VERSION="${RC1_VERSION:-$VERSION}"
TOPRE_VERSION="${RC1_TOPRE_VERSION:-0x0A00000B}"
NKRO="${RC1_NKRO:-1}"
VIAL="${RC1_VIAL:-$NKRO}"
[[ "$NKRO" =~ ^[01]$ ]] || { echo "RC1_NKRO must be 0 or 1" >&2; exit 1; }
[[ "$VIAL" =~ ^[01]$ ]] || { echo "RC1_VIAL must be 0 or 1" >&2; exit 1; }

[[ -e "$FW/third_party/tinyusb/LICENSE" ]] || {
  echo "third_party/tinyusb missing: git submodule update --init firmware/third_party/tinyusb" >&2; exit 1; }

rm -rf "$FW/build"
mkdir -p "$FW/build"
echo "version: $VERSION, Topre version: $TOPRE_VERSION, NKRO: $NKRO, Vial: $VIAL"
docker run --rm -e VERSION="$VERSION" -e TOPRE_VERSION="$TOPRE_VERSION" -e NKRO="$NKRO" -e VIAL="$VIAL" -v "$FW":/fw -w /fw ikarosu-toolchain bash -c '
  set -euo pipefail
  cmake -G Ninja -S . -B build -DCMAKE_TOOLCHAIN_FILE=cmake/arm-none-eabi.cmake \
        -DRC1_VERSION="$VERSION" -DRC1_TOPRE_VERSION="$TOPRE_VERSION" -DRC1_NKRO="$NKRO" -DRC1_VIAL="$VIAL" >/dev/null
  cmake --build build 2>&1 | grep -vE "^\[[0-9]+/[0-9]+\] (Building|Linking)" || true
  test -f build/ikarosu-rc1.bin
  arm-none-eabi-size build/ikarosu-rc1.elf
'
RFB="$FW/build/ikarosu-rc1-$SEMVER-c1hj.rfb"
python3 "$FW/tools/pack_rfb.py" "$FW/build/ikarosu-rc1.bin" --model C1HJ \
  --version "$(printf '%08X' "$TOPRE_VERSION")" --out "$RFB"
ls -l "$FW/build/ikarosu-rc1.elf" "$FW/build/ikarosu-rc1.bin" "$RFB"
