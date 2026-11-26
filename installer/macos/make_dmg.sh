#!/usr/bin/env bash
# Package NAM Profiling Bridge.app into a DMG; sign + notarise + staple when credentials exist.
# Usage: installer/macos/make_dmg.sh <build-dir>
set -euo pipefail

BUILD_DIR="${1:-build}"
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
# project() version, not cmake_minimum_required's
VERSION="$(sed -n '/^project(/,/)/s/.*VERSION \([0-9][0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt" | head -1)"
APP="$(find "$BUILD_DIR" -name 'NAM Profiling Bridge.app' -type d -path '*Release*' | head -1)"
CLI="$(find "$BUILD_DIR" -name npb -type f -perm -u+x -path '*Release*' | head -1)"
ENTITLEMENTS="$ROOT/installer/macos/entitlements.plist"

if [[ -z "$APP" ]]; then
  echo "App bundle not found under $BUILD_DIR" >&2
  exit 1
fi

# Confirm the binary really is universal
lipo -info "$APP/Contents/MacOS/NAM Profiling Bridge"

STAGE="$(mktemp -d)/NAM Profiling Bridge"
mkdir -p "$STAGE"
cp -R "$APP" "$STAGE/"
[[ -n "$CLI" ]] && mkdir -p "$STAGE/Command Line Tool" && cp "$CLI" "$STAGE/Command Line Tool/npb"
cp "$ROOT/README.md" "$STAGE/README.md"
ln -s /Applications "$STAGE/Applications"

SIGNED=0
if [[ -n "${SIGN_IDENTITY:-}" ]]; then
  codesign --force --deep --options runtime --timestamp --entitlements "$ENTITLEMENTS" \
    --sign "$SIGN_IDENTITY" "$STAGE/NAM Profiling Bridge.app"
  [[ -f "$STAGE/Command Line Tool/npb" ]] && codesign --force --options runtime --timestamp \
    --sign "$SIGN_IDENTITY" "$STAGE/Command Line Tool/npb"
  codesign --verify --strict --verbose=2 "$STAGE/NAM Profiling Bridge.app"
  SIGNED=1
fi

mkdir -p "$ROOT/dist"
SUFFIX=$([[ $SIGNED == 1 ]] && echo "" || echo "-unsigned")
DMG="$ROOT/dist/NAM-Profiling-Bridge-$VERSION-macOS-universal$SUFFIX.dmg"
rm -f "$DMG"
hdiutil create -volname "NAM Profiling Bridge" -srcfolder "$STAGE" -ov -format UDZO "$DMG"

if [[ $SIGNED == 1 ]]; then
  codesign --force --timestamp --sign "$SIGN_IDENTITY" "$DMG"
  if [[ -n "${APPLE_ID:-}" && -n "${APPLE_TEAM_ID:-}" && -n "${APPLE_APP_PASSWORD:-}" ]]; then
    xcrun notarytool submit "$DMG" --apple-id "$APPLE_ID" --team-id "$APPLE_TEAM_ID" \
      --password "$APPLE_APP_PASSWORD" --wait
    xcrun stapler staple "$DMG"
    xcrun stapler validate "$DMG"
    spctl --assess --type open --context context:primary-signature -v "$DMG"
  else
    echo "Notarisation credentials missing: DMG is signed but NOT notarised." >&2
  fi
fi
echo "Created $DMG"
