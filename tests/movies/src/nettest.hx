// movie: swf=11 size=320:240 fps=30
// movie: name=navget swf=11 size=320:240 fps=30 defs=navget
// URLRequest networking test (needs the node test server: tests/player/requests.spec.ts, port 18099). Reports
// with trace(): "NETTEST <name> PASS|FAIL ..." and finally "NETTEST DONE <pass>/<total>".
import flash.net.*;
import flash.events.*;
import flash.utils.ByteArray;

class Main extends flash.display.Sprite {
  static function say(m:String) {
    trace(m);
    var l = new URLLoader();
    l.addEventListener(IOErrorEvent.IO_ERROR, function(e) {});
    l.load(new URLRequest(B + "report?m=" + StringTools.urlEncode(m)));
  }

  static var B = "http://localhost:18099/";

  var pass = 0;
  var total = 0;
  var tests:Array<Void->Void> = [];

  public function new() {
    super();
    graphics.beginFill(0x888888);
    graphics.drawRect(0, 0, 320, 240);
    graphics.endFill();
    tests = [tGet, tPost, tBin, tStatus, t404, tProgress, tCookie, tNav];
    next();
  }

  function next() {
    if (tests.length == 0) {
      say("NETTEST DONE " + pass + "/" + total);
      graphics.beginFill(pass == total ? 0x22aa22 : 0xcc2222);
      graphics.drawRect(0, 0, 320, 240);
      graphics.endFill();
      return;
    }
    var t = tests.shift();
    t();
  }

  function rep(n:String, ok:Bool, info:String) {
    total++;
    if (ok) pass++;
    say("NETTEST " + n + (ok ? " PASS " : " FAIL ") + info);
    next();
  }

  function mk(n:String, req:URLRequest, fmt:URLLoaderDataFormat, ok:URLLoader->Bool,
      ?onProg:ProgressEvent->Void) {
    var l = new URLLoader();
    if (fmt != null) l.dataFormat = fmt;
    var st = -1;
    var rh:Dynamic = null;
    var done = false;
    l.addEventListener(HTTPStatusEvent.HTTP_STATUS, function(e:HTTPStatusEvent) {
      st = e.status;
      rh = Reflect.field(e, "responseHeaders");
    });
    if (onProg != null) l.addEventListener(ProgressEvent.PROGRESS, onProg);
    l.addEventListener(Event.COMPLETE, function(e) {
      if (done) return;
      done = true;
      var r = false;
      try {
        r = ok(l);
      } catch (x:Dynamic) {
        trace("exc " + x);
      }
      rep(n, r && st >= 0, "status=" + st + " hdrs=" + (rh == null ? "n/a" : "" + rh.length));
    });
    l.addEventListener(IOErrorEvent.IO_ERROR, function(e:IOErrorEvent) {
      if (done) return;
      done = true;
      rep(n, n == "e404" && st == 404, "ioerror status=" + st + " " + e.text);
    });
    l.addEventListener(SecurityErrorEvent.SECURITY_ERROR, function(e:SecurityErrorEvent) {
      if (done) return;
      done = true;
      rep(n, false, "security " + e.text);
    });
    l.load(req);
  }

  function tGet() {
    var r = new URLRequest(B + "echo");
    var v = new URLVariables();
    v.a = "1";
    v.b = "x y";
    r.data = v;
    mk("get", r, null, function(l) {
      say("get -> " + l.data);
      var j:Dynamic = haxe.Json.parse(l.data);
      return j.method == "GET" && j.url.indexOf("a=1") >= 0 && j.url.indexOf("b=x%20y") >= 0;
    });
  }

  function tPost() {
    var r = new URLRequest(B + "echo");
    r.method = URLRequestMethod.POST;
    var v = new URLVariables();
    v.a = "1";
    v.b = "x y";
    r.data = v;
    r.requestHeaders = [new URLRequestHeader("X-Test-Hdr", "foo bar")];
    mk("post", r, null, function(l) {
      say("post -> " + l.data);
      var j:Dynamic = haxe.Json.parse(l.data);
      return j.method == "POST"
        && j.body.indexOf("a=1") >= 0
        && Reflect.field(j.headers, "x-test-hdr") == "foo bar"
        && Reflect.field(j.headers, "content-type").indexOf("x-www-form-urlencoded") >= 0;
    });
  }

  function tBin() {
    var r = new URLRequest(B + "echo");
    r.method = URLRequestMethod.POST;
    r.contentType = "application/octet-stream";
    var b = new ByteArray();
    for (i in 0...256)
      b.writeByte(i);
    r.data = b;
    mk("bin", r, null, function(l) {
      say("bin -> " + l.data);
      var j:Dynamic = haxe.Json.parse(l.data);
      return j.bodyLen == 256 && j.sum == 32640
        && Reflect.field(j.headers, "content-type") == "application/octet-stream";
    });
  }

  function tStatus() {
    var r = new URLRequest(B + "hdrs");
    var l = new URLLoader();
    var st = -1;
    var rh:Dynamic = null;
    var ru:String = null;
    l.addEventListener(HTTPStatusEvent.HTTP_STATUS, function(e:HTTPStatusEvent) {
      st = e.status;
      rh = Reflect.field(e, "responseHeaders");
      ru = Reflect.field(e, "responseURL");
    });
    l.addEventListener(Event.COMPLETE, function(e) {
      var hs = "";
      if (rh != null) for (h in (rh : Array<Dynamic>))
        hs += h.name + "=" + h.value + ";";
      rep("status", st == 200 && l.data == "hdrs", "status=" + st + " rh=" + hs + " url=" + ru);
    });
    l.addEventListener(IOErrorEvent.IO_ERROR, function(e) {
      rep("status", false, "ioerror");
    });
    l.load(r);
  }

  function t404() {
    mk("e404", new URLRequest(B + "status/404"), null, function(l) {
      return false;
    });
  }

  function tProgress() {
    var n = 0;
    var partial = false;
    var last = 0.0;
    var tot = 0.0;
    mk("progress", new URLRequest(B + "big?mb=4&chunk=65536&delay=15"), URLLoaderDataFormat.BINARY,
      function(l) {
        var b:ByteArray = l.data;
        say("progress events=" + n + " partial=" + partial + " len=" + b.length + " total=" + tot);
        return b.length == 4194304 && n >= 3 && partial;
      }, function(e:ProgressEvent) {
        n++;
        tot = e.bytesTotal;
        if (e.bytesLoaded < e.bytesTotal && e.bytesLoaded > 0) partial = true;
        last = e.bytesLoaded;
      });
  }

  function tCookie() {
    var l = new URLLoader();
    l.addEventListener(Event.COMPLETE, function(e) {
      mk("cookie", new URLRequest(B + "echo?c=2"), null, function(l2) {
        say("cookie -> " + l2.data);
        var j:Dynamic = haxe.Json.parse(l2.data);
        return j.cookie.indexOf("tc=hello42") >= 0;
      });
    });
    l.addEventListener(IOErrorEvent.IO_ERROR, function(e) {
      rep("cookie", false, "setcookie ioerror");
    });
    l.load(new URLRequest(B + "setcookie"));
  }

  function tNav() { // Flash lets only one popup through per user action: GET (navget) and POST are separate builds
    #if navget
    flash.Lib.getURL(new URLRequest(B + "nav?get=1"), "_blank");
    #else
    var r = new URLRequest(B + "nav");
    r.method = URLRequestMethod.POST;
    var v = new URLVariables();
    v.p = "q";
    r.data = v;
    flash.Lib.getURL(r, "_blank");
    #end
    rep("nav", true, "issued (server log shows the hit)");
  }

  static function main() {
    flash.Lib.current.addChild(new Main());
  }
}
