#!/bin/bash
# Compiles C++ that includes avmplus's headers, with AIR's ABI and layouts.
#   AVMPLUS=<source> bash native/build/compile-avmplus.sh <source.cpp> [clang flags]
# FEATURES names the settings in native/avmplus/config (default: air-features.h).

set -e
native=$(cd "$(dirname "$0")/.." && pwd)
source=$1
shift

includes=(-I"$native/avmplus/config" -I"$AVMPLUS")
for folder in core MMgc VMPI vmbase platform platform/mac generated aot halfmoon pcre2 AVMPI; do
  includes+=(-I"$AVMPLUS/$folder")
done

exec clang++ -target armv7-apple-ios8.0.0 -mfloat-abi=soft -std=gnu++98 -fno-rtti -fno-exceptions -w \
  -nostdinc -nostdinc++ -isystem "$native/avmplus/ios-headers" -isystem "$(clang -print-resource-dir)/include" \
  -D_MAC -DAVMPLUS_IOS=1 -DVMCFG_AIRHOST "${includes[@]}" \
  -include "$native/avmplus/config/${FEATURES:-air-features.h}" "$@" "$source"
