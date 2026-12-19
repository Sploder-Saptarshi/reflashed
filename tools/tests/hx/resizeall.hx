// fps=30 size=480:300
// default StageScaleMode.SHOW_ALL: fixed 480x300 art (green top-left, magenta bottom-right, red border); Flash must scale it into the view; traces stageWidth on RESIZE (stays 480x300)
import flash.display.*;
import flash.events.*;

class Main {
  static function main() {
    var st = flash.Lib.current.stage, sp = new Sprite(), g = sp.graphics;
    flash.Lib.current.addChild(sp);
    g.beginFill(0x202020); g.drawRect(0, 0, 480, 300); g.endFill();
    g.beginFill(0x00ff00); g.drawRect(0, 0, 40, 40); g.endFill();
    g.beginFill(0xff00ff); g.drawRect(440, 260, 40, 40); g.endFill();
    g.lineStyle(2, 0xff0000); g.drawRect(1, 1, 478, 298);
    trace("START " + st.stageWidth + "x" + st.stageHeight + " mode=" + st.scaleMode);
    st.addEventListener(Event.RESIZE, function(e) { trace("RESIZE " + st.stageWidth + "x" + st.stageHeight + " mode=" + st.scaleMode); });
  }
}
