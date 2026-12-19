#!/bin/sh
# builds the corpus AS3 test SWFs: tools/tests/corpus_src/*.hx (+ T.hx harness, assets/) -> tools/tests/corpus/<name>.swf ; first line "// v=11.8" = swf-version. Usage: tools/mkcorpus.sh [names]
D=$(cd "$(dirname "$0")" && pwd); S=$D/tests/corpus_src; O=$D/tests/corpus; mkdir -p $O
names=${@:-$(cd $S && ls *.hx | sed 's/\.hx$//' | grep -v '^T$')}
for n in $names; do t=$(mktemp -d); cp $S/T.hx $t/; cp $S/$n.hx $t/Main.hx; cp -r $S/assets $t/; cp $D/tests/data.txt $O/ 2>/dev/null; v=$(sed -n '1s|^// v=\(.*\)|\1|p' $S/$n.hx)
  (cd $t && haxe -swf out.swf -main Main -swf-version ${v:-11.8} -D swf-header=320:240:30:ffffff 2>&1 | head -${ERRN:-6} | sed "s|^|$n: |"); [ -f $t/out.swf ] && cp $t/out.swf $O/$n.swf; rm -rf $t; done
