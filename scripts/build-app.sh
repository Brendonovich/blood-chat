#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
export PATH="$PWD/.toolchain/bin:$PATH"
MODE="${1:-}"
case "$MODE" in
  ""|--release) MODE_FLAGS=() ;;
  --dev) MODE_FLAGS=(--dev) ;;
  *) echo "usage: $0 [--dev|--release]" >&2; exit 2 ;;
esac
BIN="${BIN_OUT:-.build/blood-chat}"
APP="${APP_OUT:-.build/Blood Chat.app}"
mkdir -p "$(dirname "$BIN")"
if [ ${#MODE_FLAGS[@]} -gt 0 ]; then
  blood build blood_chat.main "${MODE_FLAGS[@]}" -o "$BIN"
else
  blood build blood_chat.main -o "$BIN"
fi
rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"
cp "$BIN" "$APP/Contents/MacOS/blood-chat"
cp resources/Info.plist "$APP/Contents/Info.plist"
if [ -f resources/AppIcon.icns ]; then cp resources/AppIcon.icns "$APP/Contents/Resources/AppIcon.icns"; fi
if [ -d resources/fonts ]; then cp -R resources/fonts "$APP/Contents/Resources/fonts"; fi
IDENTITY="${CODE_SIGN_IDENTITY:--}"
if [ "$IDENTITY" = "-" ]; then
  codesign --force --sign - "$APP" >/dev/null 2>&1 || true
else
  codesign --force --options runtime --timestamp --sign "$IDENTITY" "$APP"
  codesign --verify --deep --strict "$APP"
fi
echo "built $APP"