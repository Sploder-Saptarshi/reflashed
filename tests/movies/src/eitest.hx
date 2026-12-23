// movie: swf=11 size=320:240 fps=30
// ExternalInterface test. Needs the page to define window.eiTest(...) -> echoes; see
// tests/player/external-interface.spec.ts. Reports through ExternalInterface.call("eiReport", msg) and paints
// the centre green when everything passed.
import flash.external.ExternalInterface;

class Main extends flash.display.Sprite {
  static function main() {
    flash.Lib.current.addChild(new Main());
  }

  var pass = 0;
  var total = 0;
  var log = "";

  public function new() {
    super();
    graphics.beginFill(0x888888);
    graphics.drawRect(0, 0, 320, 240);
    graphics.endFill();
    var av = ExternalInterface.available;
    chk("available", av == true);
    if (!av) return;
    ExternalInterface.addCallback("echo", function(x:Dynamic):Dynamic {
      return x;
    });
    ExternalInterface.addCallback("add", function(a:Float, b:Float):Float {
      return a + b;
    });
    ExternalInterface.addCallback("hello", function():String {
      return "hello from AS3";
    });
    ExternalInterface.addCallback("setColor", function(c:Int) {
      graphics.beginFill(c);
      graphics.drawRect(0, 0, 320, 240);
      graphics.endFill();
    });
    ExternalInterface.addCallback("fail", function():Void {
      throw "boom";
    });
    ExternalInterface.addCallback("callPage", function(n:String, a:Dynamic):Dynamic {
      return ExternalInterface.call(n, a);
    });
    var r:Dynamic;
    r = ExternalInterface.call("eiTest", 42);
    chk("int", r == 42);
    r = ExternalInterface.call("eiTest", 1.5);
    chk("double", r == 1.5);
    r = ExternalInterface.call("eiTest", "a<b>&\"q\" \u00e9");
    chk("string", r == "a<b>&\"q\" \u00e9");
    r = ExternalInterface.call("eiTest", true);
    chk("bool", r == true);
    r = ExternalInterface.call("eiTest", null);
    chk("null", r == null);
    r = ExternalInterface.call("eiTest", [1, "two", [3], {z: 4}]);
    chk("array", r != null && r.length == 4 && r[0] == 1 && r[1] == "two" && r[2][0] == 3 && r[3].z == 4);
    r = ExternalInterface.call("eiTest", {
      a: 1,
      b: "x",
      c: [true, false],
      d: {e: null}
    });
    chk("object", r != null && r.a == 1 && r.b == "x" && r.c[0] == true && r.c[1] == false && r.d.e == null);
    r = ExternalInterface.call("eiSum", 1, 2, 3);
    chk("multiarg", r == 6);
    r = ExternalInterface.call("eiNoReturn");
    chk("undefined", r == null);
    r = ExternalInterface.call("eiMissing");
    chk("missing", r == null);
    r = ExternalInterface.call("eiThrow");
    chk("throw", r == null);
    r = ExternalInterface.call("window.eiNs.deep", 5);
    chk("dotted", r == 50);
    chk("objectID", ExternalInterface.objectID != null);
    ExternalInterface.call("eiReport", "EITEST DONE " + pass + "/" + total + " " + log);
    paint();
    ExternalInterface.addCallback("ready", function() return pass == total);
    ExternalInterface.call("eiReady");
  }

  function paint() {
    graphics.beginFill(pass == total ? 0x22aa22 : 0xcc2222);
    graphics.drawRect(0, 0, 320, 240);
    graphics.endFill();
  }

  function chk(n:String, ok:Bool) {
    total++;
    if (ok) pass++;
    else
      log += " FAIL:" + n;
  }
}
