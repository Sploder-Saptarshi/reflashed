#!/bin/bash
# Build the browser extensions: tools/make_extension.sh [out dir]  -> <out>/chrome, <out>/firefox and a zip of each.
# Needs the release player as tools/make_site.sh does. Chrome: chrome://extensions, Developer mode, Load unpacked. Firefox: about:debugging.
set -e
R="$(cd "$(dirname "$0")/.." && pwd)"; OUT="${1:-$R/build/extension}"; OUT="$(mkdir -p "$OUT" && cd "$OUT" && pwd)"
AIR_WASM="${AIR_WASM:-/home/user/dl/air/w/pl/air_player.opt.wasm}"; AIR_WASM_NT="${AIR_WASM_NT:-$(dirname "$AIR_WASM")/../v_nt/pl/air_player.opt.wasm}"
DING_WAV="${DING_WAV:-/home/user/dl/air/w/win7/ding.wav}"
SETTINGS_SWF="${SETTINGS_SWF:-/home/user/dl/air/w/fp35/settings.swf}"
[ -f "$AIR_WASM" ] || { echo "no $AIR_WASM (build it with airwasm/player/build.sh + release.sh)"; exit 1; }
for B in chrome firefox; do
  D="$OUT/$B"; rm -rf "$D"; mkdir -p "$D/icons" "$D/ui" "$D/player/assets/fonts" "$D/player/js/air" "$D/player/js/vendor/7css"
  cp "$R"/extension/src/*.{js,html,css} "$D/"; cp "$R"/extension/icons/* "$D/icons/"; cp "$R"/extension/ui/* "$D/ui/"
  cp "$R/web/reflashed.js" "$D/player/"; cp "$R"/web/{gles2,ctxmenu,swfsize}.js "$R/web/ctxmenu.css" "$D/player/js/"; cp "$R"/web/vendor/7css/* "$D/player/js/vendor/7css/"
  # the windows' style sheets as a script: ctxmenu.js takes them from it, for pages that forbid fetching
  python3 -I -c "import json, sys; print('window.ReflashedWindowCSS = ' + json.dumps('\n'.join(open(f, encoding='utf-8').read() for f in sys.argv[1:])) + ';')" "$R/web/vendor/7css/7.scoped.css" "$R/web/ctxmenu.css" > "$D/player/js/winstyle.js"
  cp "$R"/airwasm/web/{aircapture,airgl,airglyphs,airhost,airsettings,airplayer}.js "$D/player/js/air/"
  cp "$R/web/gles2_sigs.json" "$R/airwasm/plat/gl_extra.json" "$D/player/assets/"; cp "$R"/airwasm/web/fonts/* "$D/player/assets/fonts/"
  cp "$AIR_WASM" "$D/player/assets/air_player.wasm"; if [ -f "$SETTINGS_SWF" ]; then cp "$SETTINGS_SWF" "$D/player/assets/settings.swf"; fi
  if [ -f "$DING_WAV" ]; then cp "$DING_WAV" "$D/player/assets/ding.wav"; fi   # tools/win7ding.sh
  # Chrome has had wasm tail calls since 112, Firefox since 121: for Firefox 115 the build without them goes along
  if [ $B = firefox ]; then if [ -f "$AIR_WASM_NT" ]; then cp "$AIR_WASM_NT" "$D/player/assets/air_player_nt.wasm"; else echo "no $AIR_WASM_NT: the Firefox extension will need Firefox 121 (airwasm/player/variant.sh)"; fi; else rm "$D/legacy.js"; fi
  python3 -I - "$R/extension/manifest.json" "$D/manifest.json" "$B" <<'P'
import json, os, sys
m = json.load(open(sys.argv[1]))
if sys.argv[3] == 'firefox':
    del m['minimum_chrome_version']; m['background'] = {'scripts': ['settings.js', 'policy.js', 'background.js']}
    m['web_accessible_resources'][0]['resources'] += ['page.js', 'player/reflashed.js', 'player/js/*']   # legacy.js, bridge.js
    m['browser_specific_settings'] = {'gecko': {'id': 'reflashed@reflashed', 'strict_min_version': '115.0' if os.path.exists(os.path.join(os.path.dirname(sys.argv[2]), 'player/assets/air_player_nt.wasm')) else '121.0'}}
    # addons.mozilla.org asks for this; the first Firefox 115 releases (115.15, not 115.47) refuse an extension that has it
    if os.environ.get('AMO'): m['browser_specific_settings']['gecko']['data_collection_permissions'] = {'required': ['none']}
json.dump(m, open(sys.argv[2], 'w'), indent=2)
P
  rm -f "$OUT/reflashed-$B.zip"; (cd "$D" && python3 -I -c "
import os, sys, zipfile
z = zipfile.ZipFile(sys.argv[1], 'w', zipfile.ZIP_DEFLATED, compresslevel=9)
for d, _, fs in os.walk('.'):
    for f in sorted(fs): z.write(os.path.join(d, f))
" "$OUT/reflashed-$B.zip")
done
ls -l "$OUT"/*.zip
