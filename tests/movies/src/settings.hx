// movie: swf=11.8 size=550:400 fps=24
import flash.external.ExternalInterface;
import flash.net.SharedObject;

class Main {
  static var log = "";
  static var keep:Array<Dynamic> = [];

  static function main() { // driven by tests/windows/settings-panel.spec.ts: what the movie sees of the user's settings
    var g = flash.Lib.current.graphics;
    g.beginFill(0x3366cc);
    g.drawRect(0, 0, 550, 400);
    g.endFill();
    ExternalInterface.addCallback("show", function(p:String) {
      try {
        flash.system.Security.showSettings(cast p);
        return "ok";
      } catch (e:Dynamic)
        return "" + e;
    });
    ExternalInterface.addCallback("write", function(name:String, n:Int) {
      try {
        var so = SharedObject.getLocal(name);
        keep.push(so);
        var b = new flash.utils.ByteArray();
        b.length = n;
        so.data.b = b;
        so.addEventListener("netStatus", function(e) log += e.info.code + " ");
        return "" + so.flush();
      } catch (e:Dynamic)
        return "" + e;
    });
    ExternalInterface.addCallback("size", function(name:String) {
      var so = SharedObject.getLocal(name);
      return so.data.b == null ? -1 : so.data.b.length;
    });
    ExternalInterface.addCallback("take", function() {
      var l = log;
      log = "";
      return l;
    });
    ExternalInterface.addCallback("mic", function() return "" + flash.media.Microphone.getMicrophone());
    flash.Lib.current.stage.addEventListener("mouseDown", function(_) log += "down ");
    flash.Lib.current.stage.addEventListener("keyDown", function(e) log += "key" + e.keyCode + " ");
  }
}
