#!/bin/bash
# Build the bundle and launch it, replacing the desktop.
set -euo pipefail
cd "$(dirname "$0")/.."
pkill -f '/Blood Chat[.]app/Contents/MacOS/blood-chat$' 2>/dev/null || true
sleep 0.2

# Fast local iteration by default; pass --release for an optimized build.
MODE="${1:---dev}"
case "$MODE" in
  --dev|--release) ;;
  *) echo "usage: $0 [--dev|--release]" >&2; exit 2 ;;
esac
./scripts/build-app.sh "$MODE"
open -n ".build/Blood Chat.app"
