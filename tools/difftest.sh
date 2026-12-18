#!/bin/sh
# usage: difftest.sh [names...]  -- run each tests/*.swf in wasm, compare with tests/*.ref.ppm (native reference)
D=$(cd "$(dirname "$0")" && pwd); R=$D/..; G=${G:-/home/user/work/gen32p}; E=${ELF:-/home/user/work/fp32/fp32.elf}
pass=0; fail=0
for n in ${@:-$(cd $D/tests; ls *.swf | sed 's/\.swf//')}; do
  [ -f $D/tests/$n.ref.ppm ] || { echo "SKIP $n (no native reference; browser-only)"; continue; }
  rm -f /tmp/frame.ppm
  (cd $R; EVS=$(cat $D/tests/$n.evs 2>/dev/null) WMODE=opaque RUN_SECS=${RUN_SECS:-6} timeout 200 node host/run.js $G/flash.wasm $E $D/tests/$n.swf > /tmp/run_$n.log 2>&1)
  r=; cp /tmp/frame.ppm /tmp/out_$n.ppm 2>/dev/null
  if [ -f /tmp/out_$n.ppm ] && r=$(python3 $D/cmp.py /tmp/out_$n.ppm $D/tests/$n.ref.ppm); then echo "PASS $n ($r)"; pass=$((pass+1)); else echo "FAIL $n ${r:-no frame}"; fail=$((fail+1)); fi
done
echo "pass=$pass fail=$fail"; [ $fail = 0 ]
