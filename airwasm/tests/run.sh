#!/bin/bash
# tests/run.sh <airj.wasm> [test.hx...]: build each Haxe test (class Main, static run():String) to ABC,
# run it with the JIT off and on (and with a collection at every allocation when GREEDY=1), compare.
W=$1; shift; D=$(cd "$(dirname "$0")" && pwd); T=$D/../../tools/air; R=$D/../run.mjs
tmp=$(mktemp -d); pass=0; fail=0
python3 -I -c "
import sys; sys.path.insert(0,'$T')
from abcasm import Abc,Asm
a=Abc(); m=Asm(a); M=a.qname('Main'); r=a.qname('run')
m.getlocal0().pushscope().getlex(M).callproperty(r,0).returnvalue()
idx=a.method(m.code(),max_stack=4,locals_=2,scope=(0,2)); a.scripts.append((idx,[])); a.write('$tmp/call.abc')"
for f in ${@:-$D/*.hx}; do
  n=$(basename $f .hx); mkdir -p $tmp/$n; cp $f $tmp/$n/Main.hx
  (cd $tmp/$n && haxe -swf out.swf -main Main -swf-version 11 >/dev/null 2>&1) || { echo "$n: haxe failed"; fail=$((fail+1)); continue; }
  python3 -I $T/swfabc.py $tmp/$n/out.swf $tmp/$n/raw.abc >/dev/null && python3 -I $T/abcrebase.py $tmp/$n/raw.abc $tmp/$n/t.abc 'flash.*' >/dev/null
  get() { env "$@" node $R $W $tmp/$n/t.abc $tmp/call.abc 2>&1 | grep -E "^call.abc:" | sed 's/^call.abc: //'; }
  i=$(get AIRJIT=0); j=$(get AIRJIT=1); g=""; [ -n "$GREEDY" ] && g=$(get AIRJIT=1 AIR_GC_MODE=2)
  if [ "$i" = "$j" ] && { [ -z "$GREEDY" ] || [ "$g" = "$i" ]; } && [[ "$i" == result:* ]]; then pass=$((pass+1)); echo "$n: ok  $i"
  else fail=$((fail+1)); echo "$n: DIFF"; echo "  interp: $i"; echo "  jit:    $j"; [ -n "$GREEDY" ] && echo "  greedy: $g"; fi
done
echo "$pass passed, $fail failed"; rm -rf $tmp
