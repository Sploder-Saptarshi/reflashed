#!/bin/bash
# retarget.sh <in.bc> <outdir> : armv7 iOS bitcode -> wasm32 object; writes <b>.o or <b>.fail
# Numbers out of an integer's range convert as on x86, which most Flash content was made on: int 0x80000000 (no nontrapping-fptoint:
# llc then tests the range), unsigned the low 32 bits of the 64-bit result. ARM (and wasm's trunc_sat) would clamp them.
# Layout frozen to armv7 offsets first (FreezeLayout), then triple swap, Darwin _setjmp/_longjmp renamed so
# LLVM's wasm SjLj lowering (wasm exception handling) handles avmplus's TRY/CATCH. gc-spill (GcSpill.so) then puts
# 32-bit values live across calls into the stack frame so MMgc's conservative scan sees them (NOGCSPILL=1: off).
in=$1; out=$2; b=$(basename "$in" .bc); T=${AIRTOOLS:-$(dirname "$0")}
rm -f "$out/$b.fail"
# AIR_NEON (default 1): the NEON paths AsmFix can lower run as wasm SIMD128 (0: plain C paths only, see AsmFix.cpp).
# Exported before the first opt run, where AsmFix reads it (Session 76: it was set after, so every retarget pinned the C paths)
export AIR_NEON=${AIR_NEON-1}
# arm64-slice bitcode next to bc7/ (a64/bc): functions whose ARM asm AsmFix has no port for are taken from it
export AIR_ASMONLY=${AIR_ASMONLY:-$T/asmonly.txt}
[ -n "$AIR_A64" ] || { a="$(dirname "$in")/../a64/bc"; [ -d "$a" ] && export AIR_A64=$(cd "$a" && pwd); }
opt-18 -load-pass-plugin=$T/FreezeLayout.so -load-pass-plugin=$T/AsmFix.so -load-pass-plugin=$T/ObjcLower.so ${AIR_TRACE:+-load-pass-plugin=$T/TraceFn.so} -passes="${AIR_TRACE:+trace-fn,}arm-asm-fix,objc-lower,freeze-layout,lowerinvoke,simplifycfg" "$in" -S -o "$out/$b.f.ll" 2>"$out/$b.log" || { echo opt > "$out/$b.fail"; exit; }
sed -i -E 's/^target triple = .*/target triple = "wasm32-unknown-unknown"/; /^target datalayout/d; s/^  %([0-9]+) = fptoui (double|float) ([^ ]+) to i(8|16|32)(.*)$/  %u2i.\1 = fptosi \2 \3 to i64\n  %\1 = trunc i64 %u2i.\1 to i\4\5/; s/(tail |notail )?call (noundef )?i(32|64) @llvm\.fptosi\.sat\.i(32|64)\.f(32|64)\((double|float) (noundef )?([^)]*)\)/fptosi \6 \8 to i\3/; s/^  %([0-9]+) = (tail |notail )?call (noundef )?i32 @llvm\.fptoui\.sat\.i32\.f(32|64)\((double|float) (noundef )?([^)]*)\)/  %u2i.\1 = fptosi \5 \7 to i64\n  %\1 = trunc i64 %u2i.\1 to i32/; s/"target-(cpu|features)"="[^"]*"//g; s/"frame-pointer"="[^"]*"//g; s/\bssp(strong|req)?\b//g; s/@_setjmp\b/@setjmp/g; s/@_longjmp\b/@longjmp/g; s/ personality ptr @__gxx_personality_sj0//g' "$out/$b.f.ll"
grep -E "^$b " $T/weaken.txt 2>/dev/null | while read m pre; do
  sed -i -E "s/^define (dso_local )?([^@]*)@($pre[^(]*)\(/define weak \2@\3(/; s/^@($pre[^ ]*) = (internal |private )?/@\1 = weak /" "$out/$b.f.ll"; done
grep -E "^$b " $T/irpatch.txt 2>/dev/null | while read -r m expr; do sed -i -E "$expr" "$out/$b.f.ll"; done
if [ "$b" = Interpreter ]; then python3 -I $T/interpsplit.py "$out/$b.f.ll" "$out/$b.s.ll" >> "$out/$b.log" && opt-18 -passes=simplifycfg "$out/$b.s.ll" -S -o "$out/$b.f.ll" && rm "$out/$b.s.ll"; fi
# text selection and the caret in text fields (reflashed/plat/textdraw.c)
if [ "$b" = edittext ]; then python3 -I $T/textdraw.py "$out/$b.f.ll" "$out/$b.s.ll" >> "$out/$b.log" && mv "$out/$b.s.ll" "$out/$b.f.ll" || { echo textdraw > "$out/$b.fail"; exit; }; fi
# the background threads as coroutines (ThreadCoro.cpp); LLVM splits them in the default<O2> run below
case "$b" in filestream|NetStream|AsyncAVDecoder|VP6Codec|FileReference|ShaderJobGlue|messagestream|microphone)
  opt-18 -load-pass-plugin=$T/ThreadCoro.so -passes=thread-coro "$out/$b.f.ll" -S -o "$out/$b.s.ll" 2>>"$out/$b.log" && mv "$out/$b.s.ll" "$out/$b.f.ll" || { echo threadcoro > "$out/$b.fail"; exit; };; esac
AIR_OPT=${AIR_OPT-O2}
# AIR_OPT (default O2; empty: off; O3): optimise again for wasm32 (Apple built the bitcode -Os for armv7): optsize/minsize off, then
# LLVM's pipeline with the wasm cost model, so loops vectorise to SIMD128 and inlining follows wasm's costs
if [ -n "$AIR_OPT" ]; then
  sed -i -E '/^attributes #/ { s/ (optsize|minsize)\b//g; s/= \{ +\}/= { "air-none" }/ }' "$out/$b.f.ll"
  opt-18 -mtriple=wasm32-unknown-unknown -mattr=+simd128,+bulk-memory,+sign-ext --data-layout="e-m:e-p:32:32-p10:8:8-p20:8:8-i64:64-n32:64-S128-ni:1:10:20" -passes="default<$AIR_OPT>" "$out/$b.f.ll" -S -o "$out/$b.o2.ll" 2>>"$out/$b.log" && mv "$out/$b.o2.ll" "$out/$b.f.ll" || { echo opt2 > "$out/$b.fail"; exit; }
fi
[ -n "$NOGCSPILL" ] || { GCSPILL_SAFE=${GCSPILL_SAFE:-} GCSPILL_SKIP=$T/nospill.txt opt-18 -load-pass-plugin=$T/GcSpill.so -passes=gc-spill "$out/$b.f.ll" -S -o "$out/$b.g.ll" 2>>"$out/$b.log" && mv "$out/$b.g.ll" "$out/$b.f.ll" || { echo gcspill > "$out/$b.fail"; exit; }; }
# tail calls (return_call) unless AIR_TAILCALL=0: Firefox before 121 (115 ESR) and Safari before 18.2 reject them (player/variant.sh nt)
TC=; [ "${AIR_TAILCALL:-1}" = 1 ] && TC=+tail-call,
llc-18 -O2 -mattr=+simd128,+bulk-memory,$TC+exception-handling,+sign-ext -exception-model=wasm -wasm-enable-sjlj -filetype=obj "$out/$b.f.ll" -o "$out/$b.o" 2>>"$out/$b.log" || { echo llc > "$out/$b.fail"; }
grep -v 'not a recognized feature' "$out/$b.log" > "$out/$b.log2"; mv "$out/$b.log2" "$out/$b.log"; [ -n "$KEEPLL" ] || rm -f "$out/$b.f.ll"
