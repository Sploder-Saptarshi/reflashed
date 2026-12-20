#!/bin/bash
# Build the standalone site zip from the release wasm. Usage: tools/make_site.sh [gen_dir] [out.zip]
set -e
R="$(cd "$(dirname "$0")/.." && pwd)"
GEN="${1:-/home/user/work/gen_ppr}"; ELFD="${ELF_DIR:-/home/user/work/pp403}"
OUT="${2:-/tmp/claude-0/s/038445781107/scratchpad/flash-wasm-site.zip}"
cp "$GEN/flash.opt.wasm.br" "$R/site/assets/flash.wasm.br"
cp "$GEN/got.json" "$R/site/assets/got.json"
cp "$ELFD/pp.json" "$R/site/assets/"; rm -f "$R/site/assets/pp.elf"
python3 -I -c "import brotli,sys; open(sys.argv[2],'wb').write(brotli.compress(open(sys.argv[1],'rb').read(), quality=11, lgwin=24))" "$ELFD/pp.elf" "$R/site/assets/pp.elf.br"
cp "$R/host/gles2_sigs.json" "$R/site/assets/"
cp "$R"/web/{gles2,player,jit,pp,pp_worker,pp_t_host,ctxmenu,swfsize}.js "$R/site/js/"
cp "$R/web/ctxmenu.css" "$R/site/js/"
cp "$R/web/flashwasm.js" "$R/site/flashwasm.js"; cp "$R/tools/tests/st3d.swf" "$R/tools/tests/hover.swf" "$R/site/assets/"   # polyfill entry (site root: publicPath = its directory) + the demo.html test SWFs (our own)
mkdir -p "$R/site/js/vendor/7css" && cp "$R"/web/vendor/7css/* "$R/site/js/vendor/7css/"
mkdir -p "$R/site/js/vendor/fonts" && cp "$R"/web/vendor/fonts/* "$R/site/js/vendor/fonts/"   # Liberation fonts for device-font text (Session 48)
# AIR engine (engine 'air' / the fallback without JSPI): air_player.wasm (brotli), GL tables, TrueType fonts, js/air/*.js. AIR_WASM: the built player (airwasm/player/build.sh)
AIR_WASM="${AIR_WASM:-/home/user/dl/air/w/pl/air_player.opt.wasm}"   # airwasm/player/release.sh
if [ -f "$AIR_WASM" ]; then
  python3 -I -c "import brotli,sys; open(sys.argv[2],'wb').write(brotli.compress(open(sys.argv[1],'rb').read(), quality=11, lgwin=24))" "$AIR_WASM" "$R/site/assets/air_player.wasm.br"
  cp "$R/airwasm/plat/gl_extra.json" "$R/site/assets/"; mkdir -p "$R/site/assets/fonts" && cp "$R"/airwasm/web/fonts/* "$R/site/assets/fonts/"
  mkdir -p "$R/site/js/air" && cp "$R"/airwasm/web/{airgl,airglyphs,airhost,airsettings,airplayer}.js "$R/site/js/air/"
else rm -f "$R/site/assets/air_player.wasm.br"; echo "note: no $AIR_WASM, site has no AIR engine"; fi
# threads build = the DEFAULT of site/index.html when crossOriginIsolated (JSPI build is the fallback / ?jspi=1); links with MAXMEM=2147483648: needs GEN_T/flash_t.opt.wasm.br (tools/link_threads.sh with EXPORTS=min WOPT=1, then brotli q11); skipped when missing
GEN_T="${GEN_T:-/home/user/work/gen_ppt}"
if [ -f "$GEN_T/flash_t.opt.wasm.br" ]; then cp "$GEN_T/flash_t.opt.wasm.br" "$R/site/assets/flash_t.wasm.br"; else rm -f "$R/site/assets/flash_t.wasm.br"; echo "note: no $GEN_T/flash_t.opt.wasm.br, site has no threads fallback"; fi
T="$(mktemp -d)"; mkdir "$T/flash-wasm-site"; cp -r "$R/site/." "$T/flash-wasm-site/"
mkdir -p "$(dirname "$OUT")"; rm -f "$OUT"
(cd "$T" && python3 -c "
import zipfile,os,sys
z=zipfile.ZipFile(sys.argv[1],'w',zipfile.ZIP_DEFLATED)
for d,_,fs in os.walk('flash-wasm-site'):
    for f in fs:
        p=os.path.join(d,f); z.write(p, p, zipfile.ZIP_STORED if p.endswith('.br') else zipfile.ZIP_DEFLATED)
" "$OUT")
rm -rf "$T"; ls -l "$OUT"
