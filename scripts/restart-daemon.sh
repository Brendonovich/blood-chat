#!/bin/bash
# Stop the running daemon and wait for it to exit, so the next launch starts a
# fresh daemon from the current build.
set -euo pipefail
cd "$(dirname "$0")/.."

bin=".build/Blood Chat.app/Contents/MacOS/blood-chat"
if [ ! -x "$bin" ]; then bin=".build/blood-chat"; fi
if [ -x "$bin" ]; then "$bin" --stop >/dev/null 2>&1 || true; fi

for ((i = 0; i < 30; i++)); do
  if ! pgrep -f '/blood-chat --daemon$' >/dev/null 2>&1; then exit 0; fi
  sleep 0.1
done

# A wedged or future-version daemon may never answer the stop handshake.
pkill -f '/blood-chat --daemon$' 2>/dev/null || true
for ((i = 0; i < 50; i++)); do
  if ! pgrep -f '/blood-chat --daemon$' >/dev/null 2>&1; then exit 0; fi
  sleep 0.1
done
echo "warning: daemon still shutting down" >&2
