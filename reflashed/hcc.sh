#!/bin/bash
# hcc.sh <src> [flags]: compile host C++ against avmplus headers as armv7-apple-ios (AIR's ABI)
D=$(cd "$(dirname "$0")" && pwd); A=${AVMPLUS:-/home/user/airsrc/avmplus}
src=$1; shift
INC="-I$D/avmcfg -I$A -I$A/core -I$A/MMgc -I$A/VMPI -I$A/vmbase -I$A/platform -I$A/platform/mac -I$A/generated -I$A/aot -I$A/halfmoon -I$A/pcre2 -I$A/AVMPI"
exec clang++ -target armv7-apple-ios8.0.0 -mfloat-abi=soft -std=gnu++98 -fno-rtti -fno-exceptions -nostdinc -nostdinc++ \
  -isystem $D/dsys -isystem $(clang -print-resource-dir)/include -w \
  -D_MAC -DAVMPLUS_IOS=1 -DVMCFG_AIRHOST $INC -include $D/avmcfg/${FEAT:-air-features.h} "$@" "$src"
