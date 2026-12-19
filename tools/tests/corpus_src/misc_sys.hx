// v=11.8
import flash.system.*; import flash.display.*; import flash.ui.*; import flash.net.*;
class Main { static function main() { T.start(); T.guard(function() {
  T.check(Capabilities.version.indexOf("32") > 0 || Capabilities.version.length > 3, 1); var a = Capabilities.os + Capabilities.language + Capabilities.screenResolutionX + Capabilities.pixelAspectRatio + Capabilities.hasAudio + Capabilities.serverString + Capabilities.cpuArchitecture + Capabilities.screenDPI;
  T.check(System.totalMemory > 0, 2); System.gc(); T.check(Security.sandboxType != null, 3); var st = flash.Lib.current.stage; st.scaleMode = StageScaleMode.NO_SCALE; st.align = StageAlign.TOP_LEFT; st.quality = StageQuality.HIGH; st.frameRate = 30; T.check(st.frameRate == 30, 4);
  T.check(st.stageWidth == 320, 5); var ds = st.displayState; st.showDefaultContextMenu = false; var cm = new ContextMenu(); cm.hideBuiltInItems(); cm.customItems.push(new ContextMenuItem("x")); flash.Lib.current.contextMenu = cm;
  Mouse.hide(); Mouse.show(); Mouse.cursor = MouseCursor.BUTTON; Mouse.cursor = MouseCursor.AUTO; var mt = Multitouch.supportsTouchEvents; var kb = Keyboard.capsLock; var lc = new LocalConnection(); lc.client = {}; try { lc.connect("corpus13"); lc.close(); } catch (e:Dynamic) {}
  var d = Date.now(); T.check(d.getFullYear() > 2020 && d.getTimezoneOffset() != 12345, 6); var uv = new URLVariables("a=1&b=2"); T.check(uv.b == "2", 7); T.check(flash.external.ExternalInterface.available == true || flash.external.ExternalInterface.available == false, 8);
  var fr = new FileReference(); var cl = flash.desktop.Clipboard.generalClipboard; var nc = new NetConnection(); nc.connect(null); var ver = Capabilities.isDebugger; T.check(Std.string(IME.enabled) != null, 9);
 var ld = flash.Lib.current.loaderInfo; T.check(ld.url.length > 0 && ld.parameters != null && ld.frameRate > 0, 11);
  T.check(flash.Lib.current.stage.color == 0xffffff, 12); T.pass(); }); } }
