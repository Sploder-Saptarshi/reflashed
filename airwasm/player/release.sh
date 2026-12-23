#!/bin/bash
# release.sh <workdir>: the release player from <workdir>/pl/air_player.wasm (build.sh): wasm-opt -O3 (about a quarter
# smaller, names dropped), then brotli -> <workdir>/pl/air_player.opt.wasm and .opt.wasm.br (tools/make_site.sh: AIR_WASM)
set -e
P=$1/pl
TC=--enable-tail-call; [ "${AIR_TAILCALL:-1}" = 1 ] || TC=   # player/variant.sh nt: no tail calls
wasm-opt -O3 --strip-debug --strip-producers --enable-simd --enable-bulk-memory --enable-exception-handling $TC --enable-nontrapping-float-to-int \
  --enable-sign-ext --enable-mutable-globals $P/air_player.wasm -o $P/air_player.opt.wasm
python3 -I -c "import brotli,sys; open(sys.argv[2],'wb').write(brotli.compress(open(sys.argv[1],'rb').read(), quality=11, lgwin=24))" $P/air_player.opt.wasm $P/air_player.opt.wasm.br
ls -l $P/air_player.wasm $P/air_player.opt.wasm $P/air_player.opt.wasm.br
