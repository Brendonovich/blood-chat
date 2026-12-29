#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
export PATH="$PWD/.toolchain/bin:$PATH"
mkdir -p .build
blood build blood_chat.main -o .build/blood-chat
APP=".build/Blood Chat.app"
rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"
cp .build/blood-chat "$APP/Contents/MacOS/blood-chat"
cp resources/Info.plist "$APP/Contents/Info.plist"
if [ -f resources/AppIcon.icns ]; then cp resources/AppIcon.icns "$APP/Contents/Resources/AppIcon.icns"; fi
codesign --force --sign - "$APP" >/dev/null 2>&1 || true
echo "built $APP"