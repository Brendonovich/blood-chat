#!/bin/bash
# Build, sign and package the macOS app and OBS plugin into .build/dist/.
# Set CODE_SIGN_IDENTITY to a Developer ID Application identity, or "-" for ad-hoc.
set -euo pipefail
cd "$(dirname "$0")/.."

VERSION=$(plutil -extract CFBundleShortVersionString raw resources/Info.plist)
ARCH=$(uname -m)
case "$ARCH" in
  arm64|x86_64) ;;
  *) echo "Unsupported architecture: $ARCH" >&2; exit 1 ;;
esac

IDENTITY="${CODE_SIGN_IDENTITY:--}"
if [ "$IDENTITY" = "-" ]; then
  echo "warning: ad-hoc signing; set CODE_SIGN_IDENTITY for distribution" >&2
fi
export CODE_SIGN_IDENTITY="$IDENTITY"

./scripts/build-obs-plugin.sh

WORK="$PWD/.build/dist-work"
STAGE=""
trap 'rm -rf "$WORK"; [ -z "$STAGE" ] || rm -rf "$STAGE"' EXIT
rm -rf "$WORK"
mkdir -p "$WORK"
APP="$WORK/Blood Chat.app"
APP_OUT="$APP" BIN_OUT="$WORK/blood-chat" ./scripts/build-app.sh --release
if [ "$IDENTITY" != "-" ]; then
  SIGN_INFO="$(codesign -dv --verbose=4 "$APP" 2>&1)"
  if ! grep -qx "Authority=$IDENTITY" <<<"$SIGN_INFO"; then
    echo "app was not signed with $IDENTITY" >&2; exit 1
  fi
fi
PLUGIN="$PWD/.build/obs/BloodChat.plugin"
cp -R "$PLUGIN" "$WORK/BloodChat.plugin"
PLUGIN="$WORK/BloodChat.plugin"
DIST="$PWD/.build/dist"
APP_BASE="Blood-Chat-${VERSION}-macos-${ARCH}"
OBS_BASE="BloodChat-OBS-${VERSION}-macos-${ARCH}"
mkdir -p "$DIST"
rm -f "$DIST/$APP_BASE.dmg" "$DIST/$APP_BASE.zip" "$DIST/$OBS_BASE.zip" "$DIST/SHA256SUMS.txt"

ditto -c -k --sequesterRsrc --keepParent "$APP" "$DIST/$APP_BASE.zip"
ditto -c -k --sequesterRsrc --keepParent "$PLUGIN" "$DIST/$OBS_BASE.zip"

STAGE=$(mktemp -d)
ditto "$APP" "$STAGE/Blood Chat.app"
ln -s /Applications "$STAGE/Applications"
hdiutil create -quiet -volname "Blood Chat" -srcfolder "$STAGE" -ov -format UDZO "$DIST/$APP_BASE.dmg"
xattr -cr "$DIST/$APP_BASE.dmg"

(
  cd "$DIST"
  shasum -a 256 "$APP_BASE.dmg" "$APP_BASE.zip" "$OBS_BASE.zip" > SHA256SUMS.txt
)

echo "artifacts in $DIST:"
ls -lh "$DIST/$APP_BASE.dmg" "$DIST/$APP_BASE.zip" "$DIST/$OBS_BASE.zip" "$DIST/SHA256SUMS.txt"
