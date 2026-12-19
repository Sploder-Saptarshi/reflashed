// fps=30
@:file("assets/v_flv1.flv") class FlvA extends flash.utils.ByteArray {}
@:file("assets/v_h264.flv") class FlvB extends flash.utils.ByteArray {}
class Main extends flash.display.Sprite {
  var v:flash.media.Video; var bd = new flash.display.BitmapData(160,120,false,0); var prev = 0.; var changes = 0; var frames = 0; var ind = new flash.display.Shape();
  var t = new flash.text.TextField(); var ns:flash.net.NetStream;
  public function new() {
    super();
    var h264 = flash.Lib.current.loaderInfo.parameters.codec == "h264";
    var nc = new flash.net.NetConnection(); nc.connect(null);
    ns = new flash.net.NetStream(nc);
    ns.client = { onMetaData: function(o:Dynamic) { trace("meta " + o.width + "x" + o.height + " " + o.videocodecid); }, onXMPData: function(o:Dynamic) {} };
    ns.addEventListener(flash.events.NetStatusEvent.NET_STATUS, function(e:flash.events.NetStatusEvent) { trace("ns " + e.info.code); });
    ns.addEventListener(flash.events.AsyncErrorEvent.ASYNC_ERROR, function(e) { trace("async " + e); });
    v = new flash.media.Video(160,120); v.x = 80; v.y = 20; addChild(v); v.attachNetStream(ns);
    ns.play(null);
    ns.appendBytes(h264 ? new FlvB() : new FlvA());
    addChild(ind); t.y = 150; t.width = 320; t.height = 80; t.textColor = 0; t.background = true; t.backgroundColor = 0xffffff; addChild(t);
    addEventListener(flash.events.Event.ENTER_FRAME, onf);
  }
  function onf(_) {
    bd.fillRect(bd.rect, 0); bd.draw(v);
    var s = 0.; var px = bd.getVector(bd.rect); for (p in px) s += (p & 255) + ((p >> 8) & 255) + ((p >> 16) & 255);
    frames++; if (Math.abs(s - prev) > 1000) changes++; prev = s;
    ind.graphics.clear(); ind.graphics.beginFill(changes > 3 ? 0x00cc00 : 0xcc0000); ind.graphics.drawRect(0,0,20,20); ind.graphics.endFill();
    t.text = "frames=" + frames + " changes=" + changes + " sum=" + s + " t=" + ns.time + " vw=" + v.videoWidth;
    if (frames % 15 == 0) trace(t.text);
  }
  static function main() { flash.Lib.current.addChild(new Main()); }
}
