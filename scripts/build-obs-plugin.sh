#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
out="$PWD/.build/obs"
plugin="$out/BloodChat.plugin"
plugins="$HOME/Library/Application Support/obs-studio/plugins"
dest="$plugins/BloodChat.plugin"
check_install() {
  if pgrep -x OBS >/dev/null; then echo "Quit OBS first" >&2; exit 1; fi
  if [[ -e "$dest" && $(plutil -extract CFBundleIdentifier raw "$dest/Contents/Info.plist") != dev.brendonovich.blood-chat ]]; then
    echo "Refusing to replace unknown bundle: $dest" >&2; exit 1
  fi
}
case ${1:-build} in
  uninstall) check_install; rm -rf "$dest"; exit ;;
  install) check_install ;;
  build) ;;
  *) echo "Usage: $0 [build|install|uninstall]" >&2; exit 2 ;;
esac
export BLOOD=${BLOOD:-"$PWD/.toolchain/bin/blood"}
export BLOOD_SRC=${BLOOD_SRC:-"$HOME/github.com/anomalyco/blood"}
qt=${QT_SDK:-"$PWD/../blood-obs/.build/qt"}
obs=${OBS_APP:-/Applications/OBS.app}
[[ $(plutil -extract CFBundleShortVersionString raw "$obs/Contents/Info.plist") == 32.0.4 ]] || { echo "Expected OBS 32.0.4"; exit 1; }
grep -q 'QT_VERSION_STR "6.8.3"' "$qt/lib/QtCore.framework/Headers/qconfig.h" || { echo "Set QT_SDK to the OBS Qt 6.8.3 SDK"; exit 1; }
python3 obs/scripts/stage.py
(cd .build/obs-work && "$BLOOD" pkg lock && "$BLOOD" check && "$BLOOD" test)
obs/scripts/archive.sh --workspace .build/obs-work --package blood_chat --out "$out"
mkdir -p "$out/assets"
ditto resources/fonts "$out/assets/fonts"
cmake -S obs -B "$out" -DCMAKE_OSX_ARCHITECTURES=arm64 -DQT_SDK="$qt" -DOBS_APP="$obs"
cmake --build "$out" --parallel
IDENTITY="${CODE_SIGN_IDENTITY:--}"
if [ "$IDENTITY" = "-" ]; then
  codesign --force --sign - "$plugin"
else
  codesign --force --timestamp --sign "$IDENTITY" "$plugin"
fi
codesign --verify --deep --strict "$plugin"
python3 obs/scripts/check.py "$out"
if [[ ${1:-} == install ]]; then
  check_install
  if [[ -e "$plugins/BloodDemo.plugin" ]]; then
    echo "Move BloodDemo.plugin outside the OBS plugins directory before installing" >&2; exit 1
  fi
  mkdir -p "$plugins"
  rm -rf "$dest"
  ditto "$plugin" "$dest"
  codesign --verify --deep --strict "$dest"
  echo "Installed $dest"
fi
