#!/bin/bash
# Fetch the pinned Blood toolchain (compiler + std store + docs) into .toolchain/.
#
# The compiler and packages are built from a pinned Blood source commit (the latest
# release seed v0.0.26 predates the single-line field caret fix). The release seed is
# only downloaded to bootstrap the self-build.
set -euo pipefail
cd "$(dirname "$0")/.."

VERSION="0.0.26"
REV="8575dd9acb021f1af55cb6f0637362e851ce24da"
ROOT="$PWD/.toolchain"
BIN="$ROOT/bin"

if [ -x "$BIN/blood" ] && [ -s "$BIN/std-store/sysroot.k2" ] && [ "$(cat "$ROOT/share/blood/rev" 2>/dev/null || true)" = "$REV" ]; then
  echo "Blood source @ ${REV:0:9} already installed in .toolchain/"
  exit 0
fi

case "$(uname -sm)" in
  "Darwin arm64")  asset="blood-${VERSION}-macos-arm64.tar.gz" ;;
  "Linux x86_64")  asset="blood-${VERSION}-linux-x86_64.tar.gz" ;;
  *) echo "No Blood ${VERSION} archive for $(uname -sm)" >&2; exit 1 ;;
esac

tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT

# Release seed compiler used to build the pinned source revision.
url="https://github.com/anomalyco/blood/releases/download/v${VERSION}/${asset}"
if command -v gh >/dev/null 2>&1 && gh auth status >/dev/null 2>&1; then
  gh release download "v${VERSION}" -R anomalyco/blood --pattern "$asset" -D "$tmp" --clobber
else
  echo "Downloading $url"
  curl -fL --retry 3 -o "$tmp/$asset" "$url"
fi
mkdir -p "$tmp/seed"
tar xzf "$tmp/$asset" -C "$tmp/seed"

# Pinned Blood source (compiler + std + packages).
src_url="https://github.com/anomalyco/blood/archive/${REV}.tar.gz"
echo "Downloading Blood source @ ${REV:0:9}"
if command -v curl >/dev/null 2>&1; then
  curl -fL --retry 3 -o "$tmp/blood-src.tar.gz" "$src_url"
else
  gh api "repos/anomalyco/blood/tarball/$REV" > "$tmp/blood-src.tar.gz"
fi
mkdir -p "$tmp/blood-src"
tar xzf "$tmp/blood-src.tar.gz" -C "$tmp/blood-src" --strip-components=1

seed="$tmp/seed/blood"
(
  cd "$tmp/blood-src"
  "$seed" build --dev blood.drive.main -o "$tmp/blood" --db "$tmp/db" >/dev/null
  "$tmp/blood" build --std-store "$tmp/std-store" --db "$tmp/db" >/dev/null
)

mkdir -p "$BIN" "$ROOT/share/blood"
install -m 0755 "$tmp/blood" "$BIN/blood"
if [ -x "$tmp/seed/blood-dev" ]; then
  install -m 0755 "$tmp/seed/blood-dev" "$BIN/blood-dev"
fi
rm -rf "$BIN/std-store"
cp -R "$tmp/std-store" "$BIN/std-store"
rm -rf "$ROOT/share/blood/guide"
cp -R "$tmp/blood-src/docs/guide" "$ROOT/share/blood/guide"
rm -rf "$ROOT/share/blood/skill"
mkdir -p "$ROOT/share/blood/skill"
if [ -d "$tmp/blood-src/skills/blood" ]; then
  cp -R "$tmp/blood-src/skills/blood/." "$ROOT/share/blood/skill/"
fi
printf '%s\n' "$REV" > "$ROOT/share/blood/rev"
echo "Installed $("$BIN/blood" --version) (source @ ${REV:0:9}) into .toolchain/"
