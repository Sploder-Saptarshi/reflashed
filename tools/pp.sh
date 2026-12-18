#!/bin/sh
# PPAPI build+run cycle: tools/pp.sh [swf]  (env: WMODE, RUN_SECS, NOBUILD=1) -> /tmp/pp.log
G=${G:-/home/user/work/gen_pp}; E=${ELF:-/home/user/work/pp403/pp.elf}; S=${1:-$PWD/tools/tests/st3d.swf}
[ -n "$NOBUILD" ] || ELF=$E timeout 550 ./build.sh $G > /tmp/pp_build.log 2>&1 || { tail -20 /tmp/pp_build.log; exit 1; }
(cd $G && WMODE=${WMODE:-direct} RUN_SECS=${RUN_SECS:-3} timeout ${TMO:-150} ${NODE:-/home/user/work/node24/node_modules/node/bin/node --wasm-stack-switching-stack-size=131072 --liftoff-only --stack-size=60000} /home/user/flash-wasm-recomp/host/run.js flash.wasm $E $S > /tmp/pp.log 2>&1)
grep -v "mmap addr\|PPB_GetInterface" /tmp/pp.log | cut -c1-220 | tail -${TAIL:-40}
