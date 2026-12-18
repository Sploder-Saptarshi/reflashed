#!/bin/sh
# usage: pack.sh <gen_dir>  -- writes flash.wasm.gz (gzip -9) and flash.wasm.br (brotli q11) next to flash.wasm and prints sizes
G=${1:?gen dir}
gzip -9 -c $G/flash.wasm > $G/flash.wasm.gz
node -e "const z=require('zlib'),fs=require('fs');const b=fs.readFileSync('$G/flash.wasm');fs.writeFileSync('$G/flash.wasm.br',z.brotliCompressSync(b,{params:{[z.constants.BROTLI_PARAM_QUALITY]:+(process.env.BQ||11),[z.constants.BROTLI_PARAM_LGWIN]:24,[z.constants.BROTLI_PARAM_SIZE_HINT]:b.length}}))"
ls -l $G/flash.wasm $G/flash.wasm.gz $G/flash.wasm.br | awk '{print $5, $9}'
