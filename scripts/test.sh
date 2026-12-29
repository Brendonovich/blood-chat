#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
BLOOD="${BLOOD:-$PWD/.toolchain/bin/blood}"
if [ ! -x "$BLOOD" ]; then
  echo "Blood toolchain missing; run ./scripts/bootstrap.sh first" >&2
  exit 1
fi
"$BLOOD" check
"$BLOOD" test "$@"