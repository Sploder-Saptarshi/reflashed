// movie: swf=11 size=480:300 fps=30 defs=dontWaitStage
// default StageScaleMode.SHOW_ALL: fixed 480x300 art (green top-left, magenta bottom-right, red border);
// Flash must scale it into the view; traces stageWidth on RESIZE (stays 480x300)
import flash.display.*;
import flash.events.*;
import flash.net.*;

class Main {
  // trace() is not captured by this build: also report through a relative URL (test harness: route
  // */report?m=...)
  static function say(m:String) {
    trace(m);
    var l = new URLLoader();
    l.addEventListener(IOErrorEvent.IO_ERROR, function(e) {});
    l.load(new URLRequest("report?m=" + StringTools.urlEncode(m)));
  }

  static function main() {
    var st = flash.Lib.current.stage, sp = new Sprite(), g = sp.graphics;
    flash.Lib.current.addChild(sp);
    g.beginFill(0x202020);
    g.drawRect(0, 0, 480, 300);
    g.endFill();
    g.beginFill(0x00ff00);
    g.drawRect(0, 0, 40, 40);
    g.endFill();
    g.beginFill(0xff00ff);
    g.drawRect(440, 260, 40, 40);
    g.endFill();
    g.lineStyle(2, 0xff0000);
    g.drawRect(1, 1, 478, 298);
    say("START "
      + st.stageWidth
      + "x"
      + st.stageHeight
      + " mode="
      + st.scaleMode
      + " align=["
      + st.align
      + "]");
    st.addEventListener(Event.RESIZE, function(e) {
      say("RESIZE "
        + st.stageWidth
        + "x"
        + st.stageHeight
        + " mode="
        + st.scaleMode
        + " align=["
        + st.align
        + "]");
    });
  }
}
