#!/bin/bash
# occ.sh <src.m> <out.bc> [flags]: compile framework Objective-C as armv7-apple-ios bitcode (AIR's ABI), MRC
D=$(cd "$(dirname "$0")" && pwd); src=$1; out=$2; shift 2
exec clang -target armv7-apple-ios8.0.0 -mfloat-abi=soft -fobjc-runtime=ios-8.0 -fno-objc-arc -O2 -std=gnu11 \
  -nostdinc -isystem $(clang -print-resource-dir)/include -I$D/fw -Wno-objc-root-class -Wno-incomplete-implementation \
  -Werror=objc-method-access -Wno-deprecated-objc-isa-usage -fno-objc-convert-messages-to-runtime-calls "$@" -emit-llvm -c "$src" -o "$out"
