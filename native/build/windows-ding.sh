#!/bin/bash
# Fetches Windows 7's "Default Beep" (Windows Ding.wav), which Windows plays for a click on a window that a dialog
# blocks: the click on the movie behind About. It is Microsoft's, so it is never committed; without it there is no
# sound.
#   bash native/build/windows-ding.sh [out.wav, default $W/windows/ding.wav]

set -e
target=${1:-${W:?set W to the work folder}/windows/ding.wav}
checksum=7020a1c64207ad8e60062d5400e1332bd07d95bb59cc82af2dd4b39347c64a76
archive=https://archive.org/download/windows-7-default-sound-schemes_202101
file='Windows%207%20Default%20Sound%20Schemes.zip/Windows%207%20Default%20Sound%20Schemes%2FWindows%20Ding.wav'

is_right() {
  echo "$checksum  $1" | sha256sum -c --status 2> /dev/null
}

if is_right "$target"; then
  exit
fi
mkdir -p "$(dirname "$target")"
curl -fsSL --retry 3 -m 90 -o "$target.part" "$archive/$file"
if ! is_right "$target.part"; then
  rm -f "${target:?}.part"
  echo "windows-ding.sh: not the expected file" >&2
  exit 1
fi
mv "$target.part" "$target"
