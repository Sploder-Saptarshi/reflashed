// movie: swf=32 size=200:200 fps=30
// AirDiff: what AIR answers differently from Flash Player. Every line is traced; the expected
// output is Adobe's Windows projector 32.0.0.465's (tests/movies/airdiff.txt; lines about the machine itself
// are left out of it).
import flash.system.Capabilities;
import flash.system.IME;
import flash.system.System;
import flash.ui.*;
import flash.events.*;
import flash.text.TextField;
import flash.text.TextFormat;
import flash.net.FileReference;
import flash.display.Sprite;

class Main {
  static function t(n:String, f:Void->Dynamic) {
    var r:String;
    try {
      r = Std.string(f());
    } catch (e:flash.errors.Error) {
      r = "!" + Type.getClassName(Type.getClass(e)) + "#" + e.errorID;
    } catch (e:Dynamic) {
      r = "!" + e;
    }
    untyped __global__["trace"](n + "=" + r);
  }

  static function j(a:Array<Dynamic>)
    return a.map(Std.string).join("|");

  static function flags(o:Dynamic, names:Array<String>)
    return [for (n in names) n + ":" + Reflect.getProperty(o, n)].join(",");

  static var BI = ["save", "zoom", "quality", "play", "loop", "rewind", "forwardAndBack", "print"];
  static var CL = ["cut", "copy", "paste", "clear", "selectAll"];

  static function main() {
    var touch = Multitouch.supportsTouchEvents;
    t("caps", function() return j([
      Capabilities.playerType == "Desktop",
      Capabilities.version.substr(0, 3) == "IOS",
      Capabilities.manufacturer.substr(0, 6),
      Capabilities.screenDPI,
      Capabilities.cpuArchitecture,
      Capabilities.hasPrinting,
      Capabilities.maxLevelIDC,
      Capabilities.supports32BitProcesses
    ]));
    t("kbd", function() return j([Keyboard.hasVirtualKeyboard, Keyboard.physicalKeyboardType]));
    if (!touch) {
      t("mt", function() return j([
        Std.string(Multitouch.inputMode),
        Std.string(Multitouch.maxTouchPoints),
        Std.string(Multitouch.supportedGestures),
        Std.string(Multitouch.supportsGestureEvents)
      ]));
      t("mt.set", function() {
        Multitouch.inputMode = MultitouchInputMode.TOUCH_POINT;
        return Multitouch.inputMode;
      });
      t("mt.set2", function() {
        Multitouch.inputMode = MultitouchInputMode.GESTURE;
        return Multitouch.inputMode;
      });
    }
    t("accel", function() {
      var a = new flash.sensors.Accelerometer();
      a.addEventListener("update", function(_) {});
      a.setRequestedUpdateInterval(50);
      return flash.sensors.Accelerometer.isSupported + "|" + a.muted;
    });
    t("geo", function() return flash.sensors.Geolocation.isSupported);
    t("geo.new", function() return new flash.sensors.Geolocation().muted);
    t("ime.sup", function() return IME.isSupported);
    t("ime.mode", function() {
      IME.enabled = true;
      IME.conversionMode = flash.system.IMEConversionMode.ALPHANUMERIC_HALF;
      return IME.conversionMode;
    });
    t("ime.comp", function() {
      IME.setCompositionString("a");
      return "ok";
    });
    t("ime.conv", function() {
      IME.doConversion();
      return "ok";
    });
    var m = new ContextMenu();
    t("cm", function() return flags(m.builtInItems, BI));
    t("cm.clip", function() return m.clipboardMenu + "|" + flags(m.clipboardItems, CL));
    t("cm.hide", function() {
      m.hideBuiltInItems();
      return flags(m.builtInItems, BI);
    });
    t("cm.set", function() {
      m.clipboardMenu = true;
      m.clipboardItems.copy = true;
      m.clipboardItems.selectAll = false;
      m.link = new flash.net.URLRequest("x");
      return m.clipboardMenu + "|" + flags(m.clipboardItems, CL) + "|" + m.link.url;
    });
    t("cm.clone", function() {
      m.customItems.push(new ContextMenuItem("a", true, false, false));
      var c = m.clone();
      var i = c.customItems[0];
      return j([
        c == m,
        c.customItems.length,
        i == m.customItems[0],
        i.caption,
        i.separatorBefore,
        i.enabled,
        i.visible,
        c.clipboardMenu,
        flags(c.clipboardItems, CL),
        flags(c.builtInItems, BI),
        c.link == null ? "null" : c.link.url
      ]);
    });
    t("cm.sup", function() return ContextMenu.isSupported);
    var tf = new TextField();
    t("tf.menu", function() return tf.contextMenu);
    t("sp.menu", function() return new Sprite().contextMenu);
    t("fr", function() return new FileReference().creator);
    t("fr.name", function() return new FileReference().name);
    t("gest", function() return Std.string(untyped new TransformGestureEvent("gestureSwipe").velocity));
    t("print", function() {
      var p = new flash.printing.PrintJob();
      var r = flash.printing.PrintJob.isSupported
        + "|"
        + Std.string(p.orientation)
        + "|"
        + p.pageWidth
        + "|"
        + p.paperWidth;
      try {
        p.addPage(new Sprite());
      } catch (e:Dynamic) {
        r += "|" + Std.string(e).substr(0, 18);
      }
      return r;
    });
    t("clip", function() return Type.createInstance(Type.resolveClass("flash.desktop.Clipboard"), []));
    t("clip.fmt",
      function() return
        flash.desktop.Clipboard.generalClipboard.hasFormat(flash.desktop.ClipboardFormats.TEXT_FORMAT) ? "?" : "?");
    t("num", function() {
      var n = new flash.globalization.NumberFormatter("en-US");
      return j([
        n.formatNumber(-1234567.891),
        n.formatInt(1234567),
        n.fractionalDigits,
        n.trailingZeros,
        n.leadingZero,
        n.useGrouping,
        n.negativeNumberFormat,
        n.digitsType,
        n.groupingPattern
      ]);
    });
    t("cur", function() {
      var n = new flash.globalization.CurrencyFormatter("en-US");
      return j([
        n.format(-1234.5),
        n.format(-1234.5, true),
        n.format(0.5, true),
        n.fractionalDigits,
        n.trailingZeros,
        n.negativeCurrencyFormat,
        n.positiveCurrencyFormat,
        n.currencyISOCode,
        n.currencySymbol
      ]);
    });
    t("date", function() {
      var d = new flash.globalization.DateTimeFormatter("en-US");
      var x = new Date(2020, 1, 3, 14, 5, 6);
      return j([d.format(x), d.getDateTimePattern(), d.getDateStyle(), d.getTimeStyle()]);
    });
    t("date.s", function() {
      var d = new flash.globalization.DateTimeFormatter("en-US", flash.globalization.DateTimeStyle.SHORT,
        flash.globalization.DateTimeStyle.SHORT);
      var x = new Date(2020, 1, 3, 14, 5, 6);
      return j([d.format(x), d.getDateTimePattern()]);
    });
    t("date.m", function() {
      var d = new flash.globalization.DateTimeFormatter("en-US", flash.globalization.DateTimeStyle.MEDIUM,
        flash.globalization.DateTimeStyle.MEDIUM);
      var x = new Date(2020, 1, 3, 14, 5, 6);
      return j([d.format(x), d.getDateTimePattern(), d.getFirstWeekday()]);
    });
    t("coll", function() {
      var c = new flash.globalization.Collator("en-US");
      return j([
        c.compare("a", "B"),
        c.compare("a", "A"),
        c.equals("a", "A"),
        c.compare("co-op", "coop")
      ]);
    });
    t("adm", function() {
      var a = untyped __global__["flash.media.AudioDeviceManager"];
      return a.isSupported + "|" + (a.audioDeviceManager != null);
    });
    t("mic", function() return flash.media.Microphone.names.indexOf("iOSMicrophone"));
    t("drm", function() return untyped __global__["flash.net.drm.DRMManager"].isSupported);
    var hid = [];
    var x:flash.xml.XML = untyped __global__["flash.utils.describeType"](m);
    var s = Std.string(x.toXMLString());
    for (n in [
      "numItems",
      "addItem",
      "removeAllItems",
      "display",
      "items",
      "parent",
      "clone",
      "isSupported"
    ])
      if (s.indexOf('name="' + n + '"') >= 0) hid.push(n);
    t("cm.names", function() return hid.join(","));
    t("sp.cmtype", function() {
      var y = Std.string((untyped __global__["flash.utils.describeType"](new Sprite())).toXMLString());
      var i = y.indexOf('name="contextMenu"');
      return y.substr(i, 90).split("declaredBy")[0];
    });
    t("locale", function() {
      var n = new flash.globalization.NumberFormatter("xx-YY");
      return n.actualLocaleIDName + "|" + n.lastOperationStatus;
    });
    // toString() names the fields Flash Player's events have, the clipboard takes text only, and so on
    var ev:Array<Dynamic> = [
      new ErrorEvent("a", false, false, "t", 7),
      new AsyncErrorEvent("a"),
      new IOErrorEvent("a", false, false, "t", 2032),
      new SecurityErrorEvent("a", false, false, "t", 2048),
      new FocusEvent("a"),
      new KeyboardEvent("a"),
      new MouseEvent("a"),
      new GestureEvent("a"),
      new PressAndTapGestureEvent("a"),
      new TransformGestureEvent("a"),
      new TouchEvent("a"),
      new TimerEvent("a"),
      new ProgressEvent("a"),
      new HTTPStatusEvent("a"),
      new TextEvent("a"),
      new NetStatusEvent("a"),
      new StatusEvent("a"),
      new ContextMenuEvent("a"),
      new ActivityEvent("a"),
      new DataEvent("a"),
      new FullScreenEvent("a"),
      new SampleDataEvent("a"),
      new SyncEvent("a"),
      new IMEEvent("a"),
      new AccelerometerEvent("a"),
      new UncaughtErrorEvent("a")
    ];
    for (i in 0...ev.length) {
      t("ev" + i, function() return ev[i].toString());
      t("ec" + i, function() return ev[i].clone().toString());
    }
    t("url.ua", function() {
      var u = new flash.net.URLRequest("x");
      u.requestHeaders = [
        new flash.net.URLRequestHeader("User-Agent", "me"),
        new flash.net.URLRequestHeader("X-A", "b")
      ];
      return j([for (h in u.requestHeaders) Reflect.field(h, "name")]);
    });
    t("url.uaload", function() {
      var u = new flash.net.URLRequest("nofile.txt");
      u.method = "POST";
      u.data = "a";
      u.requestHeaders = [new flash.net.URLRequestHeader("User-Agent", "me")];
      var l = new flash.net.URLLoader();
      l.addEventListener("ioError", function(_) {});
      l.load(u);
      return "ok";
    });
    var bd = function(w, h) return new flash.display.BitmapData(w, h);
    var U = flash.ui.Mouse, un:Dynamic = null;
    var cd = function(v:Array<flash.display.BitmapData>, x:Float, y:Float) {
      var d = new MouseCursorData();
      if (v != null) {
        var w = new flash.Vector<flash.display.BitmapData>();
        for (b in v)
          w.push(b);
        d.data = w;
      }
      d.hotSpot = new flash.geom.Point(x, y);
      return d;
    };
    var cs:Array<Array<Dynamic>> = [
      ["n", cd([bd(8, 8)], 0, 0)],
      ["n", null],
      ["n", cd(null, 0, 0)],
      ["n", cd([], 0, 0)],
      ["n", cd([bd(8, 8)], 32, 0)],
      ["n", cd([bd(8, 8)], 0, -1)],
      ["n", cd([bd(33, 8)], 0, 0)],
      ["n", cd([bd(32, 32), null], 0, 0)],
      ["n", cd([bd(8, 8)], 20, 20)]
    ];
    for (c in cs)
      t("cur", function() {
        U.registerCursor(c[0], c[1]);
        return "ok";
      });
    t("cur.null", function() {
      U.registerCursor(null, cd([bd(8, 8)], 0, 0));
      return "ok";
    });
    t("cur.un", function() {
      U.unregisterCursor(null);
      return "ok";
    });
    t("cur.un2", function() {
      U.unregisterCursor("nobody");
      return "ok";
    });
    var ed = new TextField();
    ed.type = flash.text.TextFieldType.INPUT;
    ed.restrict = "a-c";
    ed.text = "xyz";
    ed.replaceSelectedText("q");
    t("restrict", function() return ed.text);
    t("lc.client", function() {
      var l = new flash.net.LocalConnection();
      return j([l.client == l]);
    });
    untyped __global__["trace"]("end");
  }
}
