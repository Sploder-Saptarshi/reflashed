#!/bin/sh
# native (original i386 plugin) verdict per corpus SWF: centre pixel of the dumped window; see HOWTO "Native reference". usage: tools/native_corpus.sh [names]
D=$(cd "$(dirname "$0")" && pwd)
for n in ${@:-$(cd $D/tests/corpus; ls *.swf | sed 's/\.swf//')}; do
  DISPLAY=${DISPLAY:-:9} WM=opaque NITER=${NITER:-600} timeout 90 /tmp/nat/host2 $D/tests/corpus/$n.swf /tmp/nc_$n.ppm >/tmp/nat_$n.log 2>&1
  python3 -I -c "
import sys
d=open('/tmp/nc_$n.ppm','rb').read().split(b'\n',3) if True else 0
" 2>/dev/null
  python3 -I - $n <<'PY'
import sys
n=sys.argv[1]
try:
    d=open('/tmp/nc_%s.ppm'%n,'rb').read(); p=d.split(b'\n',3); w,h=map(int,p[1].split()); px=p[3]; o=((h//2)*w+w//2)*3; r,g,b=px[o],px[o+1],px[o+2]
    v='PASS' if (r,g,b)==(0,204,0) else ('FAIL(%d)'%g if r==204 else 'PENDING/%d,%d,%d'%(r,g,b))
except Exception as e: v='NOREF '+str(e)[:40]
print(n, v)
PY
done
