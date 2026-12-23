// movie: swf=11.3 size=320:240 fps=30
// A web movie sees Flash Player's API, not AIR's (reflashed/abc/flash_api.py, the FP API series in
// reflashed/retarget/ir-patches.txt): AIR-only classes and members are hidden, a subclass may use their
// names, versions follow the movie's SWF version (Worker is SWF 17), and ContextMenuBuiltInItems.clone /
// System.disposeXML exist as in Flash Player.
import flash.events.MouseEvent;

class MyMouse extends MouseEvent {
  public var clickCount:Int = 5;
  public var commandKey:String = "cmd";

  public function new() {
    super("click");
  }
}

class MySock extends flash.net.Socket {
  public var remoteAddress:String = "here";

  public function new() {
    super();
  }
}

class Main {
  static function has(n:String):Bool {
    try {
      return untyped __global__["flash.utils.getDefinitionByName"](n) != null;
    } catch (e:Dynamic) {
      return false;
    }
  }

  static function main() {
    T.start();
    T.guard(function() {
      T.check(has("flash.display.Sprite") && has("flash.ui.ContextMenu"), 1);
      T.check(!has("flash.filesystem.File") && !has("flash.desktop.NativeApplication")
        && !has("flash.display.NativeWindow"),
        2);
      T.check(!has("flash.html.HTMLLoader") && !has("flash.net.URLRequestDefaults")
        && !has("flash.media.StageWebView"),
        3);
      T.check(!has("flash.system.Worker"), 4); // SWF 17
      var r = new flash.net.URLRequest("x");
      T.check(!(untyped __in__("userAgent", r)) && !(untyped __in__("cacheResponse", r)), 5);
      var m = new MyMouse();
      T.check(m.clickCount == 5 && m.commandKey == "cmd", 6);
      var s = new MySock();
      T.check(s.remoteAddress == "here", 7);
      var b = new flash.ui.ContextMenuBuiltInItems();
      b.zoom = false;
      var c:Dynamic = untyped b.clone();
      T.check(c != null && c != b && c.zoom == false && c.save == true, 8);
      T.check(untyped flash.system.System.disposeXML != null, 9);
      T.check(!(untyped __in__("languages", flash.system.Capabilities)), 10);
      T.pass();
    });
  }
}
