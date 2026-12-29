#!/bin/bash
# Build the bundle and launch it, replacing any running instance.
set -euo pipefail
cd "$(dirname "$0")/.."
pkill -f 'Blood Chat.app/Contents/MacOS/blood-chat' 2>/dev/null || true
sleep 0.2
./scripts/build-app.sh
open ".build/Blood Chat.app"
