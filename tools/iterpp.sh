#!/bin/sh
# PPAPI miss loop in headless Chromium: SWF=video.swf [QS=...] [WAIT=ms] tools/iterpp.sh N
# runs web/pptest.js, lifts the first call_ind_miss target into gen_pp (+ tools/extra_entries_pp.txt) and rebuilds incrementally; stops when clean. Log of the last run: /tmp/iterpp.log
G=${G:-/home/user/work/gen_pp}; E=${ELF:-/home/user/work/pp403/pp.elf}; R=$(cd "$(dirname "$0")/.." && pwd)
for i in $(seq 1 ${1:-5}); do
  (cd $R && WAIT=${WAIT:-12000} timeout 120 node web/pptest.js ${SWF:-st3d.swf} /tmp/iterpp.png > /tmp/iterpp.log 2>&1)
  a=$(grep -ao "TRAP: call_ind_miss @0x[0-9a-f]*" /tmp/iterpp.log | head -1 | sed 's/.*0x//')
  [ -z "$a" ] && { echo "clean"; break; }
  echo "miss $a"
  (cd $R && GEN_EXTRA=$R/tools/extra_entries_pp.txt python3 tools/gen.py $E $G --add $a | tail -1 && ELF=$E ./build.sh $G > /tmp/bi.log 2>&1)
done
