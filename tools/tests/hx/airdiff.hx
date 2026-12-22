// fps=30 size=200:200 swf=32
// AirDiff: what AIR answers differently from Flash Player (Session 82). Every line is traced; the expected output is Adobe's
// Windows projector 32.0.0.465's (tools/tests/airdiff.txt; lines about the machine itself are left out of it).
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
    try { r = Std.string(f()); } catch (e:flash.errors.Error) { r = "!" + Type.getClassName(Type.getClass(e)) + "#" + e.errorID; } catch (e:Dynamic) { r = "!" + e; }
    untyped __global__["trace"](n + "=" + r);
  }
  static function j(a:Array<Dynamic>) return a.map(Std.string).join("|");
  static function flags(o:Dynamic, names:Array<String>) return [for (n in names) n + ":" + Reflect.getProperty(o, n)].join(",");
  static var BI = ["save", "zoom", "quality", "play", "loop", "rewind", "forwardAndBack", "print"];
  static var CL = ["cut", "copy", "paste", "clear", "selectAll"];
  static function main() {
    var touch = Multitouch.supportsTouchEvents;
    t("caps", function() return j([Capabilities.playerType == "Desktop", Capabilities.version.substr(0, 3) == "IOS", Capabilities.manufacturer.substr(0, 6), Capabilities.screenDPI, Capabilities.cpuArchitecture, Capabilities.hasPrinting, Capabilities.maxLevelIDC, Capabilities.supports32BitProcesses]));
    t("kbd", function() return j([Keyboard.hasVirtualKeyboard, Keyboard.physicalKeyboardType]));
    if (!touch) {
      t("mt", function() return j([Std.string(Multitouch.inputMode), Std.string(Multitouch.maxTouchPoints), Std.string(Multitouch.supportedGestures), Std.string(Multitouch.supportsGestureEvents)]));
      t("mt.set", function() { Multitouch.inputMode = MultitouchInputMode.TOUCH_POINT; return Multitouch.inputMode; });
      t("mt.set2", function() { Multitouch.inputMode = MultitouchInputMode.GESTURE; return Multitouch.inputMode; });
    }
    t("accel", function() { var a = new flash.sensors.Accelerometer(); a.addEventListener("update", function(_) {}); a.setRequestedUpdateInterval(50); return flash.sensors.Accelerometer.isSupported + "|" + a.muted; });
    t("geo", function() return flash.sensors.Geolocation.isSupported);
    t("geo.new", function() return new flash.sensors.Geolocation().muted);
    t("ime.sup", function() return IME.isSupported);
    t("ime.mode", function() { IME.enabled = true; IME.conversionMode = flash.system.IMEConversionMode.ALPHANUMERIC_HALF; return IME.conversionMode; });
    t("ime.comp", function() { IME.setCompositionString("a"); return "ok"; });
    t("ime.conv", function() { IME.doConversion(); return "ok"; });
    var m = new ContextMenu();
    t("cm", function() return flags(m.builtInItems, BI));
    t("cm.clip", function() return m.clipboardMenu + "|" + flags(m.clipboardItems, CL));
    t("cm.hide", function() { m.hideBuiltInItems(); return flags(m.builtInItems, BI); });
    t("cm.set", function() { m.clipboardMenu = true; m.clipboardItems.copy = true; m.clipboardItems.selectAll = false; m.link = new flash.net.URLRequest("x"); return m.clipboardMenu + "|" + flags(m.clipboardItems, CL) + "|" + m.link.url; });
    t("cm.clone", function() { m.customItems.push(new ContextMenuItem("a", true, false, false)); var c = m.clone(); var i = c.customItems[0]; return j([c == m, c.customItems.length, i == m.customItems[0], i.caption, i.separatorBefore, i.enabled, i.visible, c.clipboardMenu, flags(c.clipboardItems, CL), flags(c.builtInItems, BI), c.link == null ? "null" : c.link.url]); });
    t("cm.sup", function() return ContextMenu.isSupported);
    var tf = new TextField();
    t("tf.menu", function() return tf.contextMenu);
    t("sp.menu", function() return new Sprite().contextMenu);
    t("fr", function() return new FileReference().creator);
    t("fr.name", function() return new FileReference().name);
    t("gest", function() return Std.string(untyped new TransformGestureEvent("gestureSwipe").velocity));
    t("print", function() { var p = new flash.printing.PrintJob(); return flash.printing.PrintJob.isSupported + "|" + Std.string(p.orientation) + "|" + p.pageWidth + "|" + p.paperWidth; });
    t("clip", function() return Type.createInstance(Type.resolveClass("flash.desktop.Clipboard"), []));
    t("clip.fmt", function() return flash.desktop.Clipboard.generalClipboard.hasFormat(flash.desktop.ClipboardFormats.TEXT_FORMAT) ? "?" : "?");
    t("num", function() { var n = new flash.globalization.NumberFormatter("en-US"); return j([n.formatNumber(-1234567.891), n.formatInt(1234567), n.fractionalDigits, n.trailingZeros, n.leadingZero, n.useGrouping, n.negativeNumberFormat, n.digitsType, n.groupingPattern]); });
    t("cur", function() { var n = new flash.globalization.CurrencyFormatter("en-US"); return j([n.format(-1234.5), n.format(-1234.5, true), n.format(0.5, true), n.fractionalDigits, n.trailingZeros, n.negativeCurrencyFormat, n.positiveCurrencyFormat, n.currencyISOCode, n.currencySymbol]); });
    t("date", function() { var d = new flash.globalization.DateTimeFormatter("en-US"); var x = new Date(2020, 1, 3, 14, 5, 6); return j([d.format(x), d.getDateTimePattern(), d.getDateStyle(), d.getTimeStyle()]); });
    t("date.s", function() { var d = new flash.globalization.DateTimeFormatter("en-US", flash.globalization.DateTimeStyle.SHORT, flash.globalization.DateTimeStyle.SHORT); var x = new Date(2020, 1, 3, 14, 5, 6); return j([d.format(x), d.getDateTimePattern()]); });
    t("date.m", function() { var d = new flash.globalization.DateTimeFormatter("en-US", flash.globalization.DateTimeStyle.MEDIUM, flash.globalization.DateTimeStyle.MEDIUM); var x = new Date(2020, 1, 3, 14, 5, 6); return j([d.format(x), d.getDateTimePattern(), d.getFirstWeekday()]); });
    t("coll", function() { var c = new flash.globalization.Collator("en-US"); return j([c.compare("a", "B"), c.compare("a", "A"), c.equals("a", "A"), c.compare("co-op", "coop")]); });
    t("adm", function() { var a = untyped __global__["flash.media.AudioDeviceManager"]; return a.isSupported + "|" + (a.audioDeviceManager != null); });
    t("mic", function() return flash.media.Microphone.names.indexOf("iOSMicrophone"));
    t("drm", function() return untyped __global__["flash.net.drm.DRMManager"].isSupported);
    var hid = [];
    var x:flash.xml.XML = untyped __global__["flash.utils.describeType"](m);
    var s = Std.string(x.toXMLString());
    for (n in ["numItems", "addItem", "removeAllItems", "display", "items", "parent", "clone", "isSupported"]) if (s.indexOf('name="' + n + '"') >= 0) hid.push(n);
    t("cm.names", function() return hid.join(","));
    t("sp.cmtype", function() { var y = Std.string((untyped __global__["flash.utils.describeType"](new Sprite())).toXMLString()); var i = y.indexOf('name="contextMenu"'); return y.substr(i, 90).split("declaredBy")[0]; });
    t("locale", function() { var n = new flash.globalization.NumberFormatter("xx-YY"); return n.actualLocaleIDName + "|" + n.lastOperationStatus; });
    untyped __global__["trace"]("end");
  }
}
