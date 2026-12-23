// movie: swf=11 size=480:300 fps=30
// StageScaleMode.NO_SCALE: traces stageWidth/stageHeight at start and on every Event.RESIZE; magenta square
// at the bottom-right corner, green at the top-left, red 1px border (the view edge)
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

  static var sp:Sprite;

  static function draw() {
    var st = flash.Lib.current.stage,
      w = st.stageWidth,
      h = st.stageHeight,
      g = sp.graphics;
    g.clear();
    g.beginFill(0x202020);
    g.drawRect(0, 0, w, h);
    g.endFill();
    g.beginFill(0x00ff00);
    g.drawRect(0, 0, 20, 20);
    g.endFill();
    g.beginFill(0xff00ff);
    g.drawRect(w - 20, h - 20, 20, 20);
    g.endFill();
    g.lineStyle(1, 0xff0000);
    g.drawRect(0, 0, w - 1, h - 1);
  }

  static function main() {
    var st = flash.Lib.current.stage;
    st.scaleMode = StageScaleMode.NO_SCALE;
    st.align = StageAlign.TOP_LEFT;
    sp = new Sprite();
    flash.Lib.current.addChild(sp);
    say("START " + st.stageWidth + "x" + st.stageHeight);
    draw();
    st.addEventListener(MouseEvent.MOUSE_DOWN, function(e) {
      say("DOWN " + Math.round(st.mouseX) + "," + Math.round(st.mouseY));
    });
    st.addEventListener(Event.RESIZE, function(e) {
      say("RESIZE " + st.stageWidth + "x" + st.stageHeight);
      draw();
    });
  }
}
