# Makes a module of armv7 iOS LLVM IR one for wasm32 (retarget.sh; sed -E).

s/^target triple = .*/target triple = "wasm32-unknown-unknown"/
/^target datalayout/d
s/"target-(cpu|features)"="[^"]*"//g
s/"frame-pointer"="[^"]*"//g
s/\bssp(strong|req)?\b//g

# Numbers outside an integer's range convert as on x86, which most Flash content was made on, not to the nearest
# integer as on ARM. To a signed one: 0x80000000 (llc tests the range, as it has no nontrapping-fptoint).
# To an unsigned one: the low 32 bits of the 64-bit integer.
s/^  %([0-9]+) = fptoui (double|float) ([^ ]+) to i(8|16|32)(.*)$/  %u2i.\1 = fptosi \2 \3 to i64\n  %\1 = trunc i64 %u2i.\1 to i\4\5/
s/(tail |notail )?call (noundef )?i(32|64) @llvm\.fptosi\.sat\.i(32|64)\.f(32|64)\((double|float) (noundef )?([^)]*)\)/fptosi \6 \8 to i\3/
s/^  %([0-9]+) = (tail |notail )?call (noundef )?i32 @llvm\.fptoui\.sat\.i32\.f(32|64)\((double|float) (noundef )?([^)]*)\)/  %u2i.\1 = fptosi \5 \7 to i64\n  %\1 = trunc i64 %u2i.\1 to i32/

# Darwin's names of the functions that LLVM lowers to wasm exceptions, and its unwinder
s/@_setjmp\b/@setjmp/g
s/@_longjmp\b/@longjmp/g
s/ personality ptr @__gxx_personality_sj0//g
