#!/bin/bash
# Fetch the pinned Blood toolchain (compiler + std store + docs) into .toolchain/.
set -euo pipefail
cd "$(dirname "$0")/.."

VERSION="0.0.26"
ROOT="$PWD/.toolchain"
BIN="$ROOT/bin"

case "$(uname -sm)" in
  "Darwin arm64")  asset="blood-${VERSION}-macos-arm64.tar.gz" ;;
  "Linux x86_64")  asset="blood-${VERSION}-linux-x86_64.tar.gz" ;;
  *) echo "No Blood ${VERSION} archive for $(uname -sm)" >&2; exit 1 ;;
esac

if [ -x "$BIN/blood" ] && "$BIN/blood" --version 2>/dev/null | grep -q "blood ${VERSION}"; then
  echo "Blood ${VERSION} already installed in .toolchain/"
  exit 0
fi

tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
url="https://github.com/anomalyco/blood/releases/download/v${VERSION}/${asset}"

if command -v gh >/dev/null 2>&1 && gh auth status >/dev/null 2>&1; then
  gh release download "v${VERSION}" -R anomalyco/blood --pattern "$asset" -D "$tmp" --clobber
else
  echo "Downloading $url"
  curl -fL --retry 3 -o "$tmp/$asset" "$url"
fi

mkdir -p "$tmp/x"
tar xzf "$tmp/$asset" -C "$tmp/x"
mkdir -p "$BIN" "$ROOT/share/blood"
cp "$tmp/x/blood" "$tmp/x/blood-dev" "$BIN/"
rm -rf "$BIN/std-store"
cp -R "$tmp/x/std-store" "$BIN/std-store"
if [ -d "$tmp/x/guide" ]; then
  rm -rf "$ROOT/share/blood/guide"
  cp -R "$tmp/x/guide" "$ROOT/share/blood/guide"
fi
if [ -d "$tmp/x/skill" ]; then
  rm -rf "$ROOT/share/blood/skill"
  mkdir -p "$ROOT/share/blood/skill"
  cp -R "$tmp/x/skill/." "$ROOT/share/blood/skill/"
fi
echo "Installed $("$BIN/blood" --version) into .toolchain/"