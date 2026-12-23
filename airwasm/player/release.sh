#!/bin/bash
# release.sh <workdir>: the release player from <workdir>/pl/air_player.wasm (build.sh): wasm-opt -O3 (about a quarter
# smaller, names dropped), then brotli -> <workdir>/pl/air_player.opt.wasm and .opt.wasm.br (tools/make_site.sh: AIR_WASM)
set -e
P=$1/pl
TC=--enable-tail-call; [ "${AIR_TAILCALL:-1}" = 1 ] || TC=   # player/variant.sh nt: no tail calls
wasm-opt -O3 --strip-debug --strip-producers --enable-simd --enable-bulk-memory --enable-exception-handling $TC --enable-nontrapping-float-to-int \
  --enable-sign-ext --enable-mutable-globals $P/air_player.wasm -o $P/air_player.opt.wasm
# Firefox 100 to 121 (at least) swap the sides of a bitselect whose mask is a constant (docs/NOTES.md, Session 98): there must be none.
# Its third operand, one deeper than the bitselect in wasm-dis's text, is the mask
wasm-dis --all-features $P/air_player.opt.wasm -o - | awk '/^ \(func /{f=$2} {match($0,/^ */);i=RLENGTH}
  k[i]&&/^ *\(/{if(k[i]++==3){k[i]=0;if(/\(v128\.const/){print "bitselect with a constant mask in function " f;n++}}} /^ *\(v128\.bitselect/{k[i+1]=1} END{exit n>0}' || { echo "use a shuffle there"; exit 1; }
python3 -I -c "import brotli,sys; open(sys.argv[2],'wb').write(brotli.compress(open(sys.argv[1],'rb').read(), quality=11, lgwin=24))" $P/air_player.opt.wasm $P/air_player.opt.wasm.br
ls -l $P/air_player.wasm $P/air_player.opt.wasm $P/air_player.opt.wasm.br
