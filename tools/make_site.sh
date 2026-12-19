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
cp "$R"/web/{gles2,player,jit,pp}.js "$R/site/js/"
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
