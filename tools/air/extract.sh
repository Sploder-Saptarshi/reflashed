#!/bin/bash
# extract.sh <objdir> <outdir> : dump __LLVM,__bitcode and __cmdline from each Mach-O .o
src=$1; out=$2; mkdir -p "$out"
for o in "$src"/*.o; do b=$(basename "$o" .o)
  llvm-objcopy-18 --dump-section __LLVM,__bitcode="$out/$b.bc" --dump-section __LLVM,__cmdline="$out/$b.cmd" "$o" 2>/dev/null || echo "NOBC $b" >> "$out/_nobc.txt"
done
