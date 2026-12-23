#!/bin/bash
# vp6c.sh <workdir>: VP6's plain C IDCT/reconstruction routines, which only the arm64 slice has (armv7 uses assembly), as module vp6c.
# Not Copy12x12: arm64's writes another layout than armv7 reads (reflashed/plat/codec.c has it).
W=$1; t=$(mktemp -d); trap 'rm -rf $t' EXIT; B=${LLVM_BC:-/usr/lib/llvm-18/bin}
x() { local m=$1; shift; $B/llvm-extract $(printf -- '--func=%s ' "$@") $W/a64/bc/$m.bc -o $t/$m.bc; }
x idctpart _Z5IDct1PsS_S_ _Z6IDct10PsS_S_ _Z8IDctSlowPsS_S_ && x reconstruct-8B93F206F33747A0 _Z12ReconBlock_CPhPsS_j &&
$B/llvm-link $t/*.bc -o $W/bc7/vp6c.bc
