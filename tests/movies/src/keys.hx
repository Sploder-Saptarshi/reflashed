// movie: swf=11.8 size=200:100 fps=24
// Keyboard and focus: every key event, activate/deactivate, and Key.isDown's AS3 twin (none), traced
// (tests/player/keyboard.spec.ts).
import flash.events.*;
import flash.display.*;

class Main {
  static function tr(s:String) {
    untyped __global__["trace"](s);
  }

  static function main() {
    var root = flash.Lib.current, st = root.stage, n = 0;
    function k(e:KeyboardEvent)
      tr((e.type == "keyDown" ? "down " : "up ")
        + [e.keyCode, e.charCode, cast(e.keyLocation, Int)].join(" ")
          + (e.shiftKey ? " S" : "")
          + (e.ctrlKey ? " C" : "")
          + (e.altKey ? " A" : ""));
    st.addEventListener("keyDown", k);
    st.addEventListener("keyUp", k);
    st.addEventListener("activate", function(e) tr("stage activate"));
    st.addEventListener("deactivate", function(e) tr("stage deactivate"));
    root.addEventListener("activate", function(e) tr("root activate"));
    root.addEventListener("deactivate", function(e) tr("root deactivate"));
    root.addEventListener("enterFrame", function(e) {
      n++;
      if (n < 4) tr("frame " + n);
      if (n == 60) tr("end");
    });
    tr("ready");
  }
}
