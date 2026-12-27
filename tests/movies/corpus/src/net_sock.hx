// movie: swf=11.8 size=320:240 fps=30
import flash.net.*;
import flash.events.*;

/** Connections that cannot be made end in Flash's own event, each its own: the tests' page has no socket proxy. */
class Main {
  static var got = 0;

  /** Passes when `d` dispatches `wanted`, fails at step `step` on any other outcome. */
  static function expect(step:Int, d:IEventDispatcher, wanted:String) {
    for (type in ["connect", "complete", "ioError", "securityError", "netStatus", "asyncError"]) {
      d.addEventListener(type, function(e:Dynamic) {
        var event:String = e.type;
        // its errorID is 0: the text has the number, with more after it in a debug player
        if (event == "securityError") event += " " + e.text.substr(0, 11);
        if (event == "netStatus") event += " " + e.info.code;
        if (event != wanted) T.fail(step, 0, event);
        else if ((got |= 1 << step) == 30) T.pass();
      });
    }
  }

  static function main() {
    T.start();
    T.guard(function() {
      // A Socket and an XMLSocket wait out their `timeout` (20 s unless the movie says so) before they give up
      var s = new Socket();
      s.timeout = 500;
      expect(1, s, "securityError Error #2048");
      s.connect("127.0.0.1", 1);
      var x = new XMLSocket();
      x.timeout = 500;
      expect(2, x, "securityError Error #2048");
      x.connect("127.0.0.1", 1);
      var l = new URLLoader();
      expect(3, l, "ioError");
      l.load(new URLRequest("nonexistent_file.bin"));
      var nc = new NetConnection();
      expect(4, nc, "netStatus NetConnection.Connect.Failed");
      nc.connect("rtmp://127.0.0.1:1/x");
    });
  }
}
