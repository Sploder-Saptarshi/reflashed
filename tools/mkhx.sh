#!/bin/sh
# builds the AS3 test SWFs from tests/hx/*.hx with haxe (apt-get install haxe)
D=$(cd "$(dirname "$0")" && pwd)
for f in $D/tests/hx/*.hx; do n=$(basename $f .hx); t=$(mktemp -d); cp $f $t/Main.hx
  (cd $t && haxe -swf out.swf -main Main -swf-version 11 -D swf-header=320:240:12:ffffff) && cp $t/out.swf $D/tests/$n.swf; rm -rf $t; done
