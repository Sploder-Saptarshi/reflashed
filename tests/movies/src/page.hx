// movie: swf=11.8 size=300:200 fps=24
import flash.external.ExternalInterface;
import flash.net.*;

class Main {
  // driven by tests/player/links.spec.ts: what the page's allowScriptAccess / allowNetworking and domain let
  // a movie do. FlashVars: go = "<window>|<address>|<POST data or nothing>", opened after the report
  static var out = "";

  static function t(name:String, f:Void->Dynamic) {
    var r;
    try {
      r = "" + f();
    } catch (e:Dynamic) {
      var m = ~/#(\d+)/;
      r = m.match("" + e) ? m.matched(1) : "" + e;
    }
    out += name + "=" + r + ";";
  }

  static function main() {
    var v = flash.Lib.current.loaderInfo.parameters,
      go:Array<String> = v.go == null ? null : (v.go : String).split("|");
    if (go == null) {
      t("available", function() return ExternalInterface.available);
      t("call", function() return ExternalInterface.call("eval", "1+2"));
      t("callback", function() {
        ExternalInterface.addCallback("hi", function(x:String) return "hi " + x);
        return "ok";
      });
      t("pageDomain", function() return flash.system.Security.pageDomain);
      t("sandbox", function() return flash.system.Security.sandboxType);
      for (w in ["_blank", "_self", "_top", "other"])
        t(w, function() {
          flash.Lib.getURL(new URLRequest("/none/" + w), w);
          return "ok";
        });
      t("javascript", function() {
        flash.Lib.getURL(new URLRequest("javascript:void(0)"), "_self");
        return "ok";
      });
      t("fscommand", function() {
        untyped __global__["flash.system.fscommand"]("x", "y");
        return "ok";
      });
    }
    var l = new URLLoader();
    l.load(new URLRequest("report?m=" + StringTools.urlEncode(out)));
    if (go != null) {
      var r = new URLRequest(go[1]);
      if (go.length > 2) {
        r.method = "POST";
        r.data = new URLVariables(go[2]);
      }
      if (go[0] == "") flash.Lib.getURL(r);
      else
        flash.Lib.getURL(r, go[0]);
    }
  }
}
