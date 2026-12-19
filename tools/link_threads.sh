#!/bin/sh
# usage: link_threads.sh [gen_dir=/home/user/work/gen_ppt]  -- relinks the EXISTING objects (compiled without atomics) with a shared memory (no JSPI variant, NOTES Session 29).
# --no-check-features: the objects lack the 'atomics'/'bulk-memory' target-feature markers; wasm-ld then still emits passive data segments + __wasm_init_memory.
set -e
G=${1:-/home/user/work/gen_ppt}; cd $G
# EXPORTS=min: release export list (same as build.sh EXPORTS=min + rt_thread_main etc.) so wasm-ld can drop unreachable code; OUT=name of the output (default flash.wasm). Then WOPT=1 runs wasm-opt (threads features) -> flash_t.opt.wasm
if [ "${EXPORTS:-all}" = min ]; then
  EXP="--export-table --export=__wasm_call_ctors --export=__stack_pointer --export=call_ind"
  for n in eax ecx edx ebx esp ebp esi edi fs_base gs_base df rt_cov_at rt_cov_count rt_gtk_activate rt_gtk_expose rt_gtk_input rt_libc_init rt_np_fill_netscape rt_np_nreq rt_np_inval rt_wake_ms rt_np_req_clear rt_np_req_notify rt_np_req_url rt_np_set_wl rt_present rt_pump rt_ring rt_ring_n rt_stderr_ptr rt_stdin_ptr rt_stdout_ptr rt_thread_entry malloc free rt_host_call rt_ppb_doc_loader rt_ppb_get_fn rt_ppb_pending rt_ppb_pump rt_ppb_set_url rt_ppb_trace rt_ppb_view rt_ppb_set_size rt_ppb_menu_done rt_ppb_invoke rt_lc_in rt_lc_ack rt_ppb_names rt_ppb_names_ver rt_ppb_set_cands rt_ppb_input_new rt_set_jspi rt_thread_main jit_call sj_run sj_resume xmm fpu_top fpu_st ci_lookup __wasm_init_memory; do EXP="$EXP --export-if-defined=$n"; done
else EXP="--export-all"; fi
wasm-ld --no-entry --growable-table $EXP --export=__stack_pointer --allow-undefined --shared-memory --no-check-features --import-memory=env,memory --initial-memory=${INITMEM:-133169152} --max-memory=${MAXMEM:-1073741824} \
  chunk_*.o dispatch.o runtime.o libc_shim.o gtk_shim.o np_shim.o ppb_shim.o cxx_pp.o gdk_draw.o cxx_shim.o alsa_shim.o sjlj.o import_stubs.o -L/usr/lib/wasm32-wasi -lc -lm \
  /usr/lib/llvm-18/lib/clang/18/lib/wasi/libclang_rt.builtins-wasm32.a -o ${OUT:-flash.wasm}
ls -l ${OUT:-flash.wasm}
if [ -n "$WOPT" ]; then wasm-opt -O1 --strip-debug --strip-producers --duplicate-function-elimination --remove-unused-module-elements --enable-threads --enable-bulk-memory --enable-exception-handling --enable-simd --enable-sign-ext --enable-mutable-globals --enable-nontrapping-float-to-int --enable-tail-call ${OUT:-flash.wasm} -o flash_t.opt.wasm && ls -l flash_t.opt.wasm; fi
