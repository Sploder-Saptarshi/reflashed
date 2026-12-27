import flash.Lib;
import flash.display.Sprite;

/**
 * Corpus harness: cover = blue-grey while pending, green (0,204,0) = pass, red (204,code,err) = fail at step `code`.
 */
class T {
  static var cover:Sprite;
  static var done = false;
  static var fails:Array<Int> = [];
  static var dv:Array<Int> = [];

  /** debug value (shown as swatches, row 2, colour = value & 0xffffff; floats x1000) */
  public static function d(v:Float) {
    dv.push(Std.int(v) & 0xffffff);
  }

  public static function start() {
    cover = new Sprite();
    paint(0x336699);
  }

  static function paint(c:Int) {
    var g = cover.graphics;
    g.clear();
    g.beginFill(c);
    g.drawRect(0, 0, 320, 240);
    g.endFill();
    for (i in 0...fails.length) {
      g.beginFill(fails[i]);
      g.drawRect(i * 10, 0, 10, 10);
      g.endFill();
    }
    for (i in 0...dv.length) {
      g.beginFill(dv[i]);
      g.drawRect(i * 10, 12, 10, 10);
      g.endFill();
    }
    Lib.current.stage.addChild(cover);
  }

  static var logger:flash.net.URLLoader;

  /** diagnostic channel: GET __log?msg on the test server (tests/player/corpus.spec.ts prints it) */
  public static function log(m:String) {
    try {
      var l = new flash.net.URLLoader();
      l.addEventListener(flash.events.IOErrorEvent.IO_ERROR, function(_) {});
      l.addEventListener(flash.events.SecurityErrorEvent.SECURITY_ERROR, function(_) {});
      l.load(new flash.net.URLRequest("__log?" + StringTools.urlEncode(m)));
    } catch (e:Dynamic) {}
  }

  public static inline function i(x:UInt):Int {
    return Std.int(x);
  }

  public static function pass() {
    if (fails.length > 0) {
      fail(fails[0], 0, "checks " + fails.join(","));
      return;
    }
    if (!done) {
      done = true;
      paint(0x00cc00);
    }
  }

  public static function fail(code:Int, err:Int = 0, ?msg:String) {
    if (!done) {
      log("FAIL " + code + (msg != null ? " " + msg : ""));
      done = true;
      paint(0xcc0000 | ((code & 255) << 8) | (err & 255));
    }
  }

  /** a failed check is recorded (swatch row 1) and the test continues; pass() then reports the first failed step */
  public static var verbose = false; // set in a test to T.log every check (hang triage)

  public static function check(c:Bool, code:Int) {
    if (verbose) log("chk " + code + (c ? " ok" : " FAIL"));
    if (!c) fails.push(code);
  }

  public static function guard(f:Void->Void) {
    try {
      f();
    } catch (e:Dynamic) {
      var id = 0;
      var em = Std.string(e) + "            ";
      for (j in 0...10)
        dv.push((em.charCodeAt(j * 3) << 16) | (em.charCodeAt(j * 3 + 1) << 8) | em.charCodeAt(j * 3 + 2));
      try {
        id = e.errorID;
      } catch (x:Dynamic) {}
      fail(250, id, Std.string(e));
    }
  }

  public static function near(a:Int, b:Int, tol:Int = 24):Bool {
    return Math.abs(((a >> 16) & 255) - ((b >> 16) & 255)) <= tol
      && Math.abs(((a >> 8) & 255) - ((b >> 8) & 255)) <= tol
      && Math.abs((a & 255) - (b & 255)) <= tol;
  }

  public static function rect(c:Int, x:Float, y:Float, w:Float, h:Float, a:Float = 1.):Sprite {
    var s = new Sprite();
    s.graphics.beginFill(c, a);
    s.graphics.drawRect(x, y, w, h);
    s.graphics.endFill();
    return s;
  }
}
