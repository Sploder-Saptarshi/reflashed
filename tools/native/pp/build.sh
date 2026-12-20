#!/bin/sh
# Build the native baseline host (Session 57): runtime/ppb_shim.c compiled for i386 against tools/native/pp/rt.h, plus pphost.c.
# Needs gcc-multilib. Output: $OUT (default /home/user/work/native/pphost).
set -e
D=$(cd "$(dirname "$0")" && pwd); R=$D/../../../runtime; OUT=${OUT:-/home/user/work/native/pphost}
B=$(mktemp -d); trap 'rm -rf "$B"' EXIT
cp "$R/ppb_shim.c" "$R/ppb_names.h" "$D/rt.h" "$D/pphost.c" "$B/"
mkdir -p "$(dirname "$OUT")"
gcc -m32 -O2 -g -w -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -fno-stack-protector -no-pie -mstackrealign -fno-omit-frame-pointer -rdynamic -o "$OUT" "$B/pphost.c" "$B/ppb_shim.c" -ldl -lpthread -lm
echo "built $OUT"
