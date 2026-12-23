// movie: swf=11 size=480:300 fps=12 defs=dontWaitStage
// Same as align.hx but sets scaleMode = NO_SCALE in AS3 (no align change): stage size must follow the element.
import flash.display.*;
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
    st.scaleMode = StageScaleMode.NO_SCALE;
    st.addEventListener(Event.ENTER_FRAME, function(e) {
      if (++n == 3) info("A");
    });
    st.addEventListener(Event.RESIZE, function(e) {
      info("RESIZE");
    });
  }
}
