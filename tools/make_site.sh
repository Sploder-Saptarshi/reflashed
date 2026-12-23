#!/bin/bash
# Build the standalone site zip (AIR engine). Usage: tools/make_site.sh [out.zip]
# Needs the release player (airwasm/player/release.sh -> $AIR_WASM, default /home/user/dl/air/w/pl/air_player.opt.wasm).
set -e
R="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${1:-/tmp/reflashed-site.zip}"
AIR_WASM="${AIR_WASM:-/home/user/dl/air/w/pl/air_player.opt.wasm}"
[ -f "$AIR_WASM" ] || { echo "no $AIR_WASM (build it with airwasm/player/build.sh + release.sh)"; exit 1; }
rm -rf "$R/site/assets" "$R/site/js"; mkdir -p "$R/site/assets/fonts" "$R/site/js/air" "$R/site/js/vendor/7css" "$R/site/js/vendor/fonts"
python3 -I -c "import brotli,sys; open(sys.argv[2],'wb').write(brotli.compress(open(sys.argv[1],'rb').read(), quality=11, lgwin=24))" "$AIR_WASM" "$R/site/assets/air_player.wasm.br"
# the player without wasm tail calls (airwasm/player/variant.sh nt) for browsers that lack them (Chrome 95-111, Firefox 100-120) and for Safari
AIR_WASM_NT="${AIR_WASM_NT:-$(dirname "$AIR_WASM")/../v_nt/pl/air_player.opt.wasm}"
if [ -f "$AIR_WASM_NT" ]; then python3 -I -c "import brotli,sys; open(sys.argv[2],'wb').write(brotli.compress(open(sys.argv[1],'rb').read(), quality=11, lgwin=24))" "$AIR_WASM_NT" "$R/site/assets/air_player_nt.wasm.br"
else echo "note: no $AIR_WASM_NT, browsers without wasm tail calls (Firefox before 121) and Safari can't load the player"; fi
cp "$R/web/gles2_sigs.json" "$R/airwasm/plat/gl_extra.json" "$R/site/assets/"; cp "$R"/airwasm/web/fonts/* "$R/site/assets/fonts/"
cp "$R"/web/{gles2,ctxmenu,swfsize}.js "$R/web/ctxmenu.css" "$R/site/js/"
cp "$R"/web/vendor/7css/* "$R/site/js/vendor/7css/"; cp "$R"/web/vendor/fonts/* "$R/site/js/vendor/fonts/"
cp "$R"/airwasm/web/{aircapture,airgl,airglyphs,airhost,airsettings,airplayer}.js "$R/site/js/air/"
# Flash Player's own Settings movie (tools/air/fp35settings.py; Adobe's data from the user's FP35 copy): without it the
# context menu's Settings opens the HTML stand-in panel
SETTINGS_SWF="${SETTINGS_SWF:-/home/user/dl/air/w/fp35/settings.swf}"
if [ -f "$SETTINGS_SWF" ]; then cp "$SETTINGS_SWF" "$R/site/assets/settings.swf"; else echo "note: no $SETTINGS_SWF, Settings uses the HTML panel"; fi
# Windows 7's ding for a click on the player behind About (tools/win7ding.sh)
DING_WAV="${DING_WAV:-$(dirname "$AIR_WASM")/../win7/ding.wav}"
if [ -f "$DING_WAV" ]; then cp "$DING_WAV" "$R/site/assets/ding.wav"; else echo "note: no $DING_WAV, About makes no sound"; fi
sz() { [ -f "$1" ] && stat -c %s "$1" || echo 0; }
sed "s/const WASM_BYTES = {}/const WASM_BYTES = { 'air_player.wasm': $(sz "$AIR_WASM"), 'air_player_nt.wasm': $(sz "$AIR_WASM_NT") }/" "$R/web/reflashed.js" > "$R/site/reflashed.js"; grep -q "WASM_BYTES = { 'air" "$R/site/reflashed.js" || { echo "no WASM_BYTES in reflashed.js"; exit 1; }
 cp "$R/extension/icons/reflashed.svg" "$R/site/reflashed.svg"; cp "$R/tools/tests/st3dtri60.swf" "$R/tools/tests/hover.swf" "$R/site/assets/"   # demo.html test SWFs (our own)
# brotli copies beside the scripts, tables and fonts: serve.py sends them, as does any server set up for ready .br files; the others use the plain ones
(cd "$R/site" && python3 -I -c "
import brotli, os
for d, _, fs in os.walk('.'):
    for f in fs:
        p = os.path.join(d, f)
        if f.endswith(('.js', '.css', '.json', '.ttf', '.html', '.svg')):
            b = open(p, 'rb').read(); c = brotli.compress(b, quality=11, lgwin=22)
            if len(c) < len(b): open(p + '.br', 'wb').write(c)
")
T="$(mktemp -d)"; mkdir "$T/reflashed-site"; cp -r "$R/site/." "$T/reflashed-site/"
mkdir -p "$(dirname "$OUT")"; rm -f "$OUT"
(cd "$T" && python3 -c "
import zipfile,os,sys
z=zipfile.ZipFile(sys.argv[1],'w',zipfile.ZIP_DEFLATED)
for d,_,fs in os.walk('reflashed-site'):
    for f in sorted(fs):
        p=os.path.join(d,f); z.write(p, p, zipfile.ZIP_STORED if p.endswith('.br') else zipfile.ZIP_DEFLATED)
" "$OUT")
rm -rf "$T"; ls -l "$OUT"
