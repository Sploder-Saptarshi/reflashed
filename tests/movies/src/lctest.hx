// movie: swf=11 size=320:240 fps=30
// LocalConnection test. Role chosen with FlashVars role=recv|send (page passes it as a SWF
// parameter; default: recv+send in one SWF).
import flash.net.LocalConnection;
import flash.events.*;

class Main extends flash.display.Sprite {
  static function main() {
    flash.Lib.current.addChild(new Main());
  }

  var got = 0;
  var lcR:LocalConnection;
  var lcS:LocalConnection;
  var status = "";

  public function new() {
    super();
    var fv:Dynamic = flash.Lib.current.loaderInfo.parameters;
    var role:String = fv.role == null ? "both" : fv.role;
    paint(0x888888);
    if (role == "recv" || role == "both") {
      lcR = new LocalConnection();
      lcR.client = this;
      lcR.allowDomain("*");
      try {
        lcR.connect("fwtest");
      } catch (e:Dynamic) {
        rep("connect error " + e);
      }
    }
    if (role == "send" || role == "both") {
      lcS = new LocalConnection();
      lcS.addEventListener(StatusEvent.STATUS, function(e:StatusEvent) {
        status += e.level + ";";
      });
      lcS.addEventListener(AsyncErrorEvent.ASYNC_ERROR, function(e) {
        status += "asyncerr;";
      });
      var t = new haxe.Timer(role == "both" ? 300 : 1500);
      t.run = function() {
        t.stop();
        lcS.send("fwtest", "onMsg", "hi", 7, {k: [1, 2]});
      };
    }
    var t2 = new haxe.Timer(4000);
    t2.run = function() {
      t2.stop();
      rep("LCTEST " + role + " got=" + got + " status=" + status);
    }
  }

  public function onMsg(s:String, n:Int, o:Dynamic) {
    got++;
    rep("LCTEST " + (flash.Lib.current.loaderInfo.parameters.role) + " recv " + s + " " + n + " " + o.k[1]);
    if (s == "hi" && n == 7 && o.k[1] == 2) paint(0x22aa22);
  }

  function paint(c:Int) {
    graphics.beginFill(c);
    graphics.drawRect(0, 0, 320, 240);
    graphics.endFill();
  }

  function rep(m:String) {
    flash.external.ExternalInterface.call("eiReport", m);
  }
}
