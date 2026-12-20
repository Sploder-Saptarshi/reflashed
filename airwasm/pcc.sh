#!/bin/bash
# pcc.sh <src.cpp> <out.bc>: platform C++ that AIR's own C++ calls, built for AIR's ABI (armv7-apple-ios, ARM C++ ABI)
src=$1; out=$2; shift 2
exec clang++ -target armv7-apple-ios8.0.0 -mfloat-abi=soft -std=gnu++11 -fno-rtti -fno-exceptions -nostdinc -nostdinc++ \
  -isystem $(clang -print-resource-dir)/include -O2 "$@" -emit-llvm -c "$src" -o "$out"
