#!/bin/bash
# Build the browser extensions: tools/make_extension.sh [out dir]  -> <out>/chrome, <out>/firefox, and with the player without tail calls
# (airwasm/player/variant.sh nt) <out>/chrome95 (Chrome 95 to 111) and <out>/firefox115 (Firefox 115 to 120); a zip of each.
# Needs the release player as tools/make_site.sh does. Chrome: chrome://extensions, Developer mode, Load unpacked. Firefox: about:debugging.
set -e
R="$(cd "$(dirname "$0")/.." && pwd)"; OUT="${1:-$R/build/extension}"; OUT="$(mkdir -p "$OUT" && cd "$OUT" && pwd)"
AIR_WASM="${AIR_WASM:-/home/user/dl/air/w/pl/air_player.opt.wasm}"; AIR_WASM_NT="${AIR_WASM_NT:-$(dirname "$AIR_WASM")/../v_nt/pl/air_player.opt.wasm}"
DING_WAV="${DING_WAV:-/home/user/dl/air/w/win7/ding.wav}"
SETTINGS_SWF="${SETTINGS_SWF:-/home/user/dl/air/w/fp35/settings.swf}"
[ -f "$AIR_WASM" ] || { echo "no $AIR_WASM (build it with airwasm/player/build.sh + release.sh)"; exit 1; }
for B in chrome firefox chrome95 firefox115; do
  case $B in chrome95|firefox115) OLD=1; [ -f "$AIR_WASM_NT" ] || { echo "no $AIR_WASM_NT: no package $B"; continue; } ;; *) OLD= ;; esac
  D="$OUT/$B"; rm -rf "$D"; mkdir -p "$D/icons" "$D/ui" "$D/player/assets/fonts" "$D/player/js/air" "$D/player/js/vendor/7css"
  cp "$R"/extension/src/*.{js,html,css} "$D/"; cp "$R"/extension/icons/* "$D/icons/"; cp "$R"/extension/ui/* "$D/ui/"
  cp "$R/web/reflashed.js" "$D/player/"; cp "$R"/web/{gles2,ctxmenu,swfsize}.js "$R/web/ctxmenu.css" "$D/player/js/"; cp "$R"/web/vendor/7css/* "$D/player/js/vendor/7css/"
  # the windows' style sheets as a script: ctxmenu.js takes them from it, for pages that forbid fetching
  python3 -I -c "import json, sys; print('window.ReflashedWindowCSS = ' + json.dumps('\n'.join(open(f, encoding='utf-8').read() for f in sys.argv[1:])) + ';')" "$R/web/vendor/7css/7.scoped.css" "$R/web/ctxmenu.css" > "$D/player/js/winstyle.js"
  cp "$R"/airwasm/web/{aircapture,airgl,airglyphs,airhost,airsettings,airplayer}.js "$D/player/js/air/"
  cp "$R/web/gles2_sigs.json" "$R/airwasm/plat/gl_extra.json" "$D/player/assets/"; cp "$R"/airwasm/web/fonts/* "$D/player/assets/fonts/"
  cp "$AIR_WASM" "$D/player/assets/air_player.wasm"; if [ -f "$SETTINGS_SWF" ]; then cp "$SETTINGS_SWF" "$D/player/assets/settings.swf"; fi
  if [ -f "$DING_WAV" ]; then cp "$DING_WAV" "$D/player/assets/ding.wav"; fi   # tools/win7ding.sh
  # one player in each package: Chrome has had wasm tail calls since 112, Firefox since 121
  if [ $OLD ]; then rm "$D/player/assets/air_player.wasm"; cp "$AIR_WASM_NT" "$D/player/assets/air_player_nt.wasm"
    grep -q 'const tailCalls = () => {' "$D/player/reflashed.js"; sed -i 's/const tailCalls = () => {/& return false;/' "$D/player/reflashed.js"; fi   # its only player, also if the browser is updated
  if [ $B = chrome95 ]; then sed -i 's#<script src="settings.js">#<script src="oldchrome.js"></script>&#' "$D"/*.html; else rm "$D/oldchrome.js"; fi
  if [ $B = chrome ]; then rm "$D/legacy.js"; fi
  python3 -I - "$R/extension/manifest.json" "$D/manifest.json" "$B" <<'P'
import json, os, sys
m = json.load(open(sys.argv[1]))
if sys.argv[3].startswith('firefox'):
    del m['minimum_chrome_version']; m['background'] = {'scripts': ['settings.js', 'policy.js', 'background.js']}
    m['web_accessible_resources'][0]['resources'] += ['page.js', 'player/reflashed.js', 'player/js/*']   # legacy.js, bridge.js
    m['browser_specific_settings'] = {'gecko': {'id': 'reflashed@reflashed', 'strict_min_version': '115.0' if sys.argv[3] == 'firefox115' else '121.0'}}
    # addons.mozilla.org asks for this; the first Firefox 115 releases (115.15, not 115.47) refuse an extension that has it
    if os.environ.get('AMO'): m['browser_specific_settings']['gecko']['data_collection_permissions'] = {'required': ['none']}
if sys.argv[3] == 'chrome95':   # a version 2 manifest: oldchrome.js says why
    import re
    bg = open(os.path.join(os.path.dirname(sys.argv[2]), 'background.js')).read(); leave = re.findall(r"'(https://[^']+/\*)'", bg[bg.index('LEAVE_ALONE'):bg.index('];')])
    m['manifest_version'] = 2; m['minimum_chrome_version'] = '95'; m['name'] += ' (Chrome 95-111)'; m['browser_action'] = m.pop('action')
    m['background'] = {'scripts': ['settings.js', 'oldchrome.js', 'policy.js', 'background.js'], 'persistent': True}
    m['permissions'] = ['storage', 'tabs', 'webRequest', 'webRequestBlocking', 'declarativeNetRequest', 'declarativeNetRequestWithHostAccess'] + m.pop('host_permissions')
    m['content_security_policy'] = m['content_security_policy']['extension_pages'].replace("'wasm-unsafe-eval'", "'unsafe-eval'")
    m['web_accessible_resources'] = m['web_accessible_resources'][0]['resources'] + ['page.js', 'player/reflashed.js', 'player/js/*']
    m['content_scripts'] = [{'matches': ['<all_urls>'], 'exclude_matches': leave, 'all_frames': True, 'match_about_blank': True, 'run_at': 'document_start', 'js': ['oldchrome.js', 'bridge.js', 'legacy.js']}]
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
