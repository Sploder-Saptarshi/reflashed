// movie: swf=11 size=480:300 fps=12 defs=dontWaitStage
// Reports stage.align / scaleMode / stageWidth x stageHeight at start (after 1 frame) and on every RESIZE,
// via report?m=. Sets nothing itself; alignns.hx is the NO_SCALE variant.
import flash.events.*;
import flash.net.*;

class Main {
  static function say(m:String) {
    var l = new URLLoader();
    l.addEventListener(IOErrorEvent.IO_ERROR, function(e) {});
    l.load(new URLRequest("report?m=" + StringTools.urlEncode(m)));
  }

  static function info(t:String) {
    var st = flash.Lib.current.stage;
    say(t
      + " align='"
      + st.align
      + "' scale="
      + st.scaleMode
      + " size="
      + st.stageWidth
      + "x"
      + st.stageHeight);
  }

  static function main() {
    var st = flash.Lib.current.stage;
    var n = 0;
    st.addEventListener(Event.ENTER_FRAME, function(e) {
      if (++n == 3) info("A");
    });
    st.addEventListener(Event.RESIZE, function(e) {
      info("RESIZE");
    });
  }
}
