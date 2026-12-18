#!/bin/sh
# usage: iter.sh N  -- run plugin, lift any missed indirect-call target incrementally, rebuild, repeat
G=/home/user/work/gen32p; E=/home/user/work/fp32/fp32.elf
for i in $(seq 1 ${1:-5}); do
  WMODE=${WMODE:-opaque} RUN_SECS=${RUN_SECS:-6} timeout 200 node host/run.js $G/flash.wasm $E /home/user/work/swf/bg.swf > /tmp/run.log 2>&1
  a=$(grep -o "TRAP: call_ind_miss @0x[0-9a-f]*" /tmp/run.log | head -1 | sed 's/.*0x//')
  [ -z "$a" ] && break
  echo "miss $a"
  python3 tools/gen.py $E $G --add $a | tail -1
  ELF=$E ./build.sh $G > /tmp/bi.log 2>&1
done
