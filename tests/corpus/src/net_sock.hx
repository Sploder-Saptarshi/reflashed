// movie: swf=11.8 size=320:240 fps=30
import flash.net.*;
import flash.events.*;

class Main {
  static var got = 0;

  static function one() {
    if (++got == 4) T.pass();
  }

  static function main() {
    T.start();
    T.guard(function() {
      var s = new Socket();
      s.addEventListener(IOErrorEvent.IO_ERROR, function(_) one());
      s.addEventListener(SecurityErrorEvent.SECURITY_ERROR, function(_) one());
      s.addEventListener(Event.CONNECT, function(_) one());
      try {
        s.connect("127.0.0.1", 1);
      } catch (e:Dynamic) {
        one();
      }
      var x = new XMLSocket();
      x.addEventListener(IOErrorEvent.IO_ERROR, function(_) one());
      x.addEventListener(SecurityErrorEvent.SECURITY_ERROR, function(_) one());
      x.addEventListener(Event.CONNECT, function(_) one());
      try {
        x.connect("127.0.0.1", 1);
      } catch (e:Dynamic) {
        one();
      }
      var l = new URLLoader();
      l.addEventListener(IOErrorEvent.IO_ERROR, function(_) one());
      l.addEventListener(SecurityErrorEvent.SECURITY_ERROR, function(_) one());
      l.addEventListener(Event.COMPLETE, function(_) T.fail(1));
      l.load(new URLRequest("nonexistent_file.bin"));
      var nc = new NetConnection();
      nc.addEventListener(NetStatusEvent.NET_STATUS, function(e) {
        one();
      });
      nc.addEventListener(IOErrorEvent.IO_ERROR, function(_) one());
      nc.addEventListener(SecurityErrorEvent.SECURITY_ERROR, function(_) {});
      nc.addEventListener(AsyncErrorEvent.ASYNC_ERROR, function(_) {});
      nc.connect("rtmp://127.0.0.1:1/x");
    });
  }
}
