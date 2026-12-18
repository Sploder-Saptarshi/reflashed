#!/bin/sh
# usage: [SWF=path] iter.sh N  -- run plugin, lift any missed indirect-call target incrementally (gen.py --add also
# appends it to tools/extra_entries.txt), rebuild, repeat up to N times
G=${G:-/home/user/work/gen32p}; E=${ELF:-/home/user/work/fp32/fp32.elf}; S=${SWF:-/home/user/work/swf/bg.swf}
for i in $(seq 1 ${1:-5}); do
  WMODE=${WMODE:-opaque} RUN_SECS=${RUN_SECS:-6} timeout 200 node host/run.js $G/flash.wasm $E $S > /tmp/run.log 2>&1
  a=$(grep -o "TRAP: call_ind_miss @0x[0-9a-f]*" /tmp/run.log | head -1 | sed 's/.*0x//')
  [ -z "$a" ] && { echo "clean: $(grep -c . /tmp/run.log) log lines"; break; }
  echo "miss $a"
  python3 tools/gen.py $E $G --add $a | tail -1
  ELF=$E ./build.sh $G > /tmp/bi.log 2>&1
done
