#!/bin/sh
# PPAPI release build: tools/pp_release.sh   (env SRC=/home/user/work/gen_pp DST=/home/user/work/gen_ppr OPT=1 to run wasm-opt -Oz)
# Reuses the lifted C and objects of the dev gendir (same -O1 flags, only the link differs): minimal exports, stripped, then gzip -9 / brotli sizes.
SRC=${SRC:-/home/user/work/gen_pp}; DST=${DST:-/home/user/work/gen_ppr}; ELF=${ELF:-/home/user/work/pp403/pp.elf}
mkdir -p $DST && cp -a -u $SRC/. $DST/ || exit 1
EXPORTS=min RELEASE=1 ELF=$ELF JOBS=${JOBS:-4} \
 EXTRA_EXPORTS="malloc free rt_host_call rt_ppb_doc_loader rt_ppb_get_fn rt_ppb_pending rt_ppb_pump rt_ppb_set_url rt_ppb_trace rt_ppb_view rt_ppb_input_new rt_set_jspi rt_thread_main rt_gtk_input" \
 $(dirname $0)/../build.sh $DST || exit 1
W=$DST/flash.wasm
if [ -n "$OPT" ]; then wasm-opt -Oz --enable-exception-handling --enable-simd --enable-bulk-memory --enable-sign-ext --enable-mutable-globals --enable-nontrapping-float-to-int $W -o $DST/flash.opt.wasm && W=$DST/flash.opt.wasm; fi
ls -l $W; echo "gzip -9: $(gzip -9 -c $W | wc -c)"
python3 -I -c "import brotli,sys; print('brotli q9 w24:', len(brotli.compress(open(sys.argv[1],'rb').read(), quality=9, lgwin=24)))" $W
