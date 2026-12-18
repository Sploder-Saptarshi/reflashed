#!/bin/sh
# usage: native_ref.sh [names...]  -- run the ORIGINAL plugin natively (needs i386 libs + Xvfb, see docs/HOWTO.md) and store tests/<n>.ref.ppm
D=$(cd "$(dirname "$0")" && pwd)
[ -x /tmp/nat/host2 ] || gcc -m32 -g -O0 -o /tmp/nat/host2 $D/native/host.c -ldl /usr/lib/i386-linux-gnu/libX11.so.6
for n in ${@:-$(cd $D/tests; ls *.swf | sed 's/\.swf//')}; do
  EVS=$(cat $D/tests/$n.evs 2>/dev/null) DISPLAY=${DISPLAY:-:9} WM=opaque NITER=${NITER:-500} timeout 60 /tmp/nat/host2 $D/tests/$n.swf $D/tests/$n.ref.ppm >/tmp/nat_$n.log 2>&1 && echo "native $n ok"
done
