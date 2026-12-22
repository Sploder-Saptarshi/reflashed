#!/bin/sh
# builds the AS3 test SWFs from tests/hx/*.hx with haxe (apt-get install haxe); fps per test via "// fps=N" first line (default 12)
D=$(cd "$(dirname "$0")" && pwd)
for f in ${1:-$D/tests/hx/*.hx}; do n=$(basename $f .hx); t=$(mktemp -d); cp $f $t/Main.hx; cp -r $D/tests/hx/assets $t/ 2>/dev/null
  fps=$(sed -n '1s|^// fps=\([0-9]*\).*|\1|p' $f); fps=${fps:-12}
  sz=$(sed -n '1s|.* size=\([0-9]*:[0-9]*\).*|\1|p' $f); sz=${sz:-320:240}   # optional "// fps=30 size=480:300" (stage size in the SWF header)
  dd=$(sed -n '1s|.* defs=\([A-Za-z_,]*\).*|\1|p' $f | sed 's/\([^,]*\),*/-D \1 /g')   # optional "defs=dontWaitStage": extra -D defines (align*.hx: flash.Boot would otherwise set stage.align="TOP_LEFT" when empty)
  v=$(sed -n '1s|.* swf=\([0-9.]*\).*|\1|p' $f); [ -n "$v" ] || v=$(grep -q RIGHT_MOUSE_DOWN $f && echo 11.2 || echo 11)   # optional "swf=32"
  (cd $t && haxe $dd -swf out.swf -main Main -swf-version $v -D swf-header=$sz:$fps:ffffff) && cp $t/out.swf $D/tests/$n.swf; rm -rf $t; done
