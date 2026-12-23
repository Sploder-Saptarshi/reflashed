// movie: swf=11.8 size=320:240 fps=30 defs=native-trace
import flash.system.*;
import flash.Lib;
import flash.utils.*;
import flash.events.*;

class P {
  static function main() {
    var c = Worker.current;
    var log = function(s:String) haxe.Log.trace(s, null);
    if (!c.isPrimordial) {
      var sh:ByteArray = c.getSharedProperty("sh");
      var out:MessageChannel = c.getSharedProperty("out");
      if (c.getSharedProperty("k") == "spin") {
        while (true) {}
      }
      for (i in 0...5) {
        sh.position = 0;
        sh.writeInt(i + 1);
        var t = Lib.getTimer();
        while (Lib.getTimer() - t < 20) {}
      }
      out.send(([1, "x", 1.5] : Array<Dynamic>));
      out.send(null);
      out.close();
      return;
    }
    var mk = function(k:String) {
      var w = WorkerDomain.current.createWorker(Lib.current.loaderInfo.bytes);
      return w;
    };
    var w = mk("a");
    var sh = new ByteArray();
    sh.length = 4;
    sh.shareable = true;
    w.setSharedProperty("sh", sh);
    var ch = w.createMessageChannel(c);
    w.setSharedProperty("out", ch);
    w.start();
    var n = 0;
    var t0 = Lib.getTimer();
    while (true) {
      sh.position = 0;
      if (sh.readInt() >= 5) break;
      n++;
      if (Lib.getTimer() - t0 > 5000) {
        log("no progress");
        break;
      }
    }
    log("main spun until 5");
    var o:Dynamic = ch.receive(true);
    log("got " + o);
    log("null " + ch.receive(true));
    try
      log("closed " + ch.receive(true))
    catch (e:Dynamic)
      log("err " + Std.string(e).substr(0, 18));
    log("state " + ch.state);
    var s = mk("spin");
    s.setSharedProperty("k", "spin");
    s.start();
    var f = 0;
    Lib.current.addEventListener(Event.ENTER_FRAME, function(_) {
      f++;
      if (f == 20) {
        log("frames go on " + s.state);
        log("term " + s.terminate() + " " + s.state);
      }
      if (f == 30) log("end " + s.state + " " + WorkerDomain.current.listWorkers().length);
    });
  }
}
