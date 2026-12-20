#!/bin/bash
# xdis.sh <so> <regex on demangled name> : disassemble matching exported functions
so=$1; pat=$2
llvm-nm-18 -D -S --defined-only "$so" | llvm-cxxfilt-18 | grep -E " [TtWw] " | grep -E "$pat" | head -${N:-3} | while read a s t name; do
  echo "== $name @$a size $s"; objdump -d --no-show-raw-insn -M intel --start-address=0x$a --stop-address=$(printf '0x%x' $((0x$a+0x$s))) "$so" | tail -n +8 | cut -c1-120
done
