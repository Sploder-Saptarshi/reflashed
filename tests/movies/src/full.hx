// movie: swf=15 size=300:200 fps=30
import flash.display.*;
import flash.events.*;
import flash.geom.Rectangle;

// full screen and fscommand (tests/player/links.spec.ts): a click asks for full
// screen, a second one leaves; everything that happens goes to the page as fscommand("fs", text). FlashVars:
// mode=interactive, rect=1 (fullScreenSourceRect, with a white right half; a click in full screen also says where
// on the stage it was)
class Full extends Sprite {
  static function main() {
    flash.Lib.current.addChild(new Full());
  }

  function say(s:String) {
    untyped __global__["flash.system.fscommand"]("fs", s);
    untyped __global__["trace"](s);
  }

  public function new() {
    super();
    var st = flash.Lib.current.stage,
      v = flash.Lib.current.loaderInfo.parameters;
    st.scaleMode = StageScaleMode.NO_SCALE;
    st.align = StageAlign.TOP_LEFT;
    graphics.beginFill(0x336699);
    graphics.drawRect(0, 0, 4000, 4000);
    if (v.rect == "1") {
      // an edge inside the source rect, to see how it is scaled up
      graphics.beginFill(0xFFFFFF);
      graphics.drawRect(200, 0, 4000, 4000);
    }
    say("start "
      + st.displayState
      + " "
      + st.stageWidth
      + "x"
      + st.stageHeight
      + " "
      + st.allowsFullScreen
      + " "
      + st.allowsFullScreenInteractive);
    if (v.rect == "1") st.fullScreenSourceRect = new Rectangle(100, 50, 200, 100);
    var want = v.mode == "interactive" ? StageDisplayState.FULL_SCREEN_INTERACTIVE : StageDisplayState.FULL_SCREEN;
    st.addEventListener(Event.RESIZE, function(_) say("resize " + st.stageWidth + "x" + st.stageHeight));
    st.addEventListener(FullScreenEvent.FULL_SCREEN,
      function(e:FullScreenEvent) say("event " + e.fullScreen + " " + e.interactive + " " + st.displayState));
    st.addEventListener("fullScreenInteractiveAccepted", function(_) say("accepted"));
    st.addEventListener(KeyboardEvent.KEY_DOWN, function(e:KeyboardEvent) say("key " + e.keyCode));
    st.addEventListener(MouseEvent.CLICK, function(e:MouseEvent) try {
      if (v.rect == "1" && st.displayState != StageDisplayState.NORMAL) say("at " + e.stageX + "," + e.stageY);
      st.displayState = st.displayState == StageDisplayState.NORMAL ? want : StageDisplayState.NORMAL;
      say("asked " + st.displayState);
    } catch (e:flash.errors.Error)
      say("error #" + e.errorID));
    try {
      st.displayState = want;
      say("allowed without a click");
    } catch (e:flash.errors.Error)
      say("no click #" + e.errorID);
  }
}
