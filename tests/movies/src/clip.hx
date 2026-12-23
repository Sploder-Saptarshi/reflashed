// movie: swf=11 size=320:240 fps=12
// The clipboard of a web movie: what setData, setDataHandler and hasFormat answer per format. Runs at once in
// Adobe's projector (which lets a movie write at any time) and on a click elsewhere, as browsers' Flash
// Player asks for one (tests/movies/clip.txt: Adobe's).
class Main {
  static function tr(s:String) {
    untyped __global__["trace"](s);
  }

  static function t(n:String, f:Void->Dynamic) {
    var r:String;
    try {
      r = Std.string(f());
    } catch (e:flash.errors.Error) {
      r = "!" + Type.getClassName(Type.getClass(e)) + "#" + e.errorID;
    }
    tr(n + "=" + r);
  }

  static function main() {
    if (flash.system.Capabilities.playerType == "StandAlone") run();
    else {
      flash.Lib.current.stage.addEventListener("click", function(_) run());
      tr("click");
    }
  }

  static function run() {
    var c:Dynamic = flash.desktop.Clipboard.generalClipboard;
    for (f in [
      "air:text",
      "air:html",
      "air:rtf",
      "air:url",
      "air:bitmap",
      "air:file list",
      "air:file promise list",
      "mine"
    ]) {
      var x:Dynamic = "x";
      if (f == "air:rtf") {
        x = new flash.utils.ByteArray();
        x.writeUTFBytes("x");
      }
      t("set " + f, function() {
        c.clear();
        return c.setData(f, x, false) + "|" + c.hasFormat(f) + "|" + c.formats;
      });
      t("handler " + f, function() {
        c.clear();
        return c.setDataHandler(f, function() return x, false) + "|" + c.hasFormat(f) + "|" + c.formats;
      });
      t("get " + f, function() return c.getData(f));
    }
    var b = new flash.utils.ByteArray();
    b.writeUTFBytes("r");
    t("many", function() {
      c.clear();
      c.setData("mine", 1);
      c.setData("air:html", "<b>h</b>");
      c.setDataHandler("two", function() return 2);
      c.setData("air:text", "t");
      c.setData("air:rtf", b);
      return c.formats;
    });
    t("clear html", function() {
      c.clearData("air:html");
      return c.formats;
    });
    t("clear mine", function() {
      c.clearData("mine");
      return c.formats;
    });
    t("clear text", function() {
      c.clearData("air:text");
      return c.formats;
    });
    t("clear none", function() {
      c.clearData("none");
      return c.formats;
    });
    t("clear null", function() {
      c.clearData(null);
      return c.formats;
    });
    t("null", function() return c.setData(null, "x"));
    t("text", function() {
      c.clear();
      return c.setData("air:text", null);
    });
    // with a paste (Ctrl+V): what comes back
    var calls = 0;
    c.setData("mine", {a: 1});
    c.setData("air:html", "<b>h</b>");
    c.setData("air:text", "t");
    c.setData("air:rtf", b);
    c.setDataHandler("late", function() {
      calls++;
      return "l" + calls;
    });
    var s = new flash.display.Sprite();
    flash.Lib.current.addChild(s);
    flash.Lib.current.stage.focus = s; // no focus, no event
    for (e in ["copy", "cut", "selectAll", "clear"])
      s.addEventListener(e, function(e) tr(e.type));
    s.addEventListener("paste", function(_) {
      for (f in ["air:text", "air:html", "air:rtf", "mine", "late", "late", "none", "air:url"])
        t("paste " + f, function():Dynamic {
          var v:Dynamic = c.getData(f);
          return f == "mine" ? v.a : v;
        });
      t("clone", function() {
        var o:Dynamic = c.getData("mine", "originalOnly"),
          d:Dynamic = c.getData("mine", "cloneOnly");
        return (o == c.getData("mine")) + "|" + (d == o) + "|" + d.a;
      });
      tr("pasted");
    });
    tr("end");
  }
}
