#!/bin/bash
# Windows 7's "Default Beep" (Windows Ding.wav of its default sound scheme), which Windows plays for a click on a window that a
# dialog blocks: the click on the movie behind About. Microsoft's file, so it is fetched and never committed; without it there is no sound.
# Usage: tools/win7ding.sh <out.wav>
set -e
SUM=7020a1c64207ad8e60062d5400e1332bd07d95bb59cc82af2dd4b39347c64a76
ok() { [ -f "$1" ] && echo "$SUM  $1" | sha256sum -c --status; }
ok "$1" && exit 0
mkdir -p "$(dirname "$1")"
curl -fsSL --retry 3 -m 90 -o "$1.part" 'https://archive.org/download/windows-7-default-sound-schemes_202101/Windows%207%20Default%20Sound%20Schemes.zip/Windows%207%20Default%20Sound%20Schemes%2FWindows%20Ding.wav'
ok "$1.part" || { rm -f "$1.part"; echo "win7ding.sh: not the expected file"; exit 1; }
mv "$1.part" "$1"
