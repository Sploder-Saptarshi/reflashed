// movie: swf=11 size=100:50 fps=20 colour=0000ff
// For tests/extension/pages.ts: a movie that sets noScale and tells scripts what it sees.
import flash.external.ExternalInterface;
import flash.system.*;

class RuffleOpt {
  static function main() {
    var s = flash.Lib.current.stage, keys:Array<String> = [], frames = 0, t0 = flash.Lib.getTimer(),
      g = flash.Lib.current.graphics, p = flash.Lib.current.loaderInfo.parameters;
    g.beginFill(0x00ff00);
    g.drawRect(10, 10, 80, 30);
    g.beginFill(0xff0000);
    g.drawRect(-40, 0, 30, 50); // red: outside the stage
    if (p.show == null) s.scaleMode = flash.display.StageScaleMode.NO_SCALE;
    s.align = cast "";
    if (Security.sandboxType == "localTrusted" && flash.Lib.current.loaderInfo.url.indexOf("file:///") == 0) {
      g.beginFill(0x00ffff);
      g.drawRect(10, 10, 80, 30);
    } // a file the visitor opened
    var t = new flash.text.TextField();
    t.defaultTextFormat = new flash.text.TextFormat("_sans", 20);
    t.text = "iiiiii"; // wider when _sans is a typewriter font
    s.addEventListener("enterFrame", function(_) frames++);
    s.addEventListener("keyDown", function(e:flash.events.KeyboardEvent) keys.push("+" + e.keyCode));
    s.addEventListener("keyUp", function(e:flash.events.KeyboardEvent) keys.push("-" + e.keyCode));
    ExternalInterface.addCallback("look", function() return [
      Std.string(s.scaleMode),
      Std.string(s.stageWidth),
      Capabilities.version,
      keys.join(""),
      Std.string(frames),
      Std.string(flash.Lib.getTimer() - t0),
      Security.sandboxType,
      flash.Lib.current.loaderInfo.url,
      p.a,
      Std.string(Math.round(t.textWidth))
    ]);
  }
}
