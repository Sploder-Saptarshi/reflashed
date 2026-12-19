#!/bin/sh
# PPAPI release build: tools/pp_release.sh   (env SRC=/home/user/work/gen_pp DST=/home/user/work/gen_ppr WOPT=1 to run wasm-opt, PACK=1 to write .br/.gz)
# Reuses the lifted C and objects of the dev gendir (same -O1 flags, only the link differs): minimal exports, stripped, then gzip -9 / brotli sizes.
SRC=${SRC:-/home/user/work/gen_pp}; DST=${DST:-/home/user/work/gen_ppr}; ELF=${ELF:-/home/user/work/pp403/pp.elf}
mkdir -p $DST && cp -a -u $SRC/. $DST/ || exit 1
EXPORTS=min RELEASE=1 ELF=$ELF JOBS=${JOBS:-4} \
 EXTRA_EXPORTS="malloc free rt_host_call rt_ppb_doc_loader rt_ppb_get_fn rt_ppb_pending rt_ppb_pump rt_ppb_set_url rt_ppb_trace rt_ppb_view rt_ppb_set_size rt_ppb_menu_done rt_ppb_invoke rt_lc_in rt_lc_in rt_lc_ack rt_ppb_names rt_ppb_names_ver rt_ppb_set_cands rt_ppb_input_new rt_set_jspi rt_thread_main rt_gtk_input jit_call sj_run sj_resume xmm fpu_top fpu_st ci_lookup" \
 $(dirname $0)/../build.sh $DST || exit 1
W=$DST/flash.wasm
# WOPT=1: light binaryen pipeline that finishes in ~2.5 min (-O1 + strip + dfe + remove-unused; -Oz needed >75 min). Re-encoding alone (no padded LEBs) takes 181 -> 160 MB raw; -O1 is 168 MB raw but compresses better.
# WOPT="<custom wasm-opt passes>" overrides. Output flash.opt.wasm (+ .br q11 / .gz when PACK=1) for serving with Content-Encoding.
if [ -n "$WOPT" ]; then P="-O1 --strip-debug --strip-producers --duplicate-function-elimination --remove-unused-module-elements"; [ "$WOPT" != 1 ] && P="$WOPT"
 wasm-opt $P --enable-exception-handling --enable-simd --enable-bulk-memory --enable-sign-ext --enable-mutable-globals --enable-nontrapping-float-to-int --enable-tail-call $W -o $DST/flash.opt.wasm && W=$DST/flash.opt.wasm; fi
ls -l $W; echo "gzip -9: $(gzip -9 -c $W | wc -c)"
python3 -I -c "import brotli,sys; print('brotli q9 w24:', len(brotli.compress(open(sys.argv[1],'rb').read(), quality=9, lgwin=24)))" $W
if [ -n "$PACK" ]; then python3 -I -c "
import brotli,gzip,sys; d=open(sys.argv[1],'rb').read(); b=brotli.compress(d, quality=11, lgwin=24); open(sys.argv[1]+'.br','wb').write(b); g=gzip.compress(d,9); open(sys.argv[1]+'.gz','wb').write(g); print('wrote .br (q11 w24)', len(b), '.gz', len(g))" $W; fi
