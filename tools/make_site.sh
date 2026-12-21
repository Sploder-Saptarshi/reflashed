#!/bin/bash
# Build the standalone site zip (AIR engine). Usage: tools/make_site.sh [out.zip]
# Needs the release player (airwasm/player/release.sh -> $AIR_WASM, default /home/user/dl/air/w/pl/air_player.opt.wasm).
set -e
R="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${1:-/tmp/flash-wasm-site.zip}"
AIR_WASM="${AIR_WASM:-/home/user/dl/air/w/pl/air_player.opt.wasm}"
[ -f "$AIR_WASM" ] || { echo "no $AIR_WASM (build it with airwasm/player/build.sh + release.sh)"; exit 1; }
rm -rf "$R/site/assets" "$R/site/js"; mkdir -p "$R/site/assets/fonts" "$R/site/js/air" "$R/site/js/vendor/7css" "$R/site/js/vendor/fonts"
python3 -I -c "import brotli,sys; open(sys.argv[2],'wb').write(brotli.compress(open(sys.argv[1],'rb').read(), quality=11, lgwin=24))" "$AIR_WASM" "$R/site/assets/air_player.wasm.br"
cp "$R/web/gles2_sigs.json" "$R/airwasm/plat/gl_extra.json" "$R/site/assets/"; cp "$R"/airwasm/web/fonts/* "$R/site/assets/fonts/"
cp "$R"/web/{gles2,ctxmenu,swfsize}.js "$R/web/ctxmenu.css" "$R/site/js/"
cp "$R"/web/vendor/7css/* "$R/site/js/vendor/7css/"; cp "$R"/web/vendor/fonts/* "$R/site/js/vendor/fonts/"
cp "$R"/airwasm/web/{airgl,airglyphs,airhost,airsettings,airplayer}.js "$R/site/js/air/"
cp "$R/web/flashwasm.js" "$R/site/flashwasm.js"; cp "$R/tools/tests/st3dtri60.swf" "$R/tools/tests/hover.swf" "$R/site/assets/"   # demo.html test SWFs (our own)
T="$(mktemp -d)"; mkdir "$T/flash-wasm-site"; cp -r "$R/site/." "$T/flash-wasm-site/"
mkdir -p "$(dirname "$OUT")"; rm -f "$OUT"
(cd "$T" && python3 -c "
import zipfile,os,sys
z=zipfile.ZipFile(sys.argv[1],'w',zipfile.ZIP_DEFLATED)
for d,_,fs in os.walk('flash-wasm-site'):
    for f in sorted(fs):
        p=os.path.join(d,f); z.write(p, p, zipfile.ZIP_STORED if p.endswith('.br') else zipfile.ZIP_DEFLATED)
" "$OUT")
rm -rf "$T"; ls -l "$OUT"
