// movie: swf=11.8 size=320:240 fps=30 defs=native-trace
import flash.system.*;
import flash.Lib;
import flash.utils.ByteArray;

class L {
  static function main() {
    var p = Worker.current.isPrimordial;
    if (p) {
      var w = WorkerDomain.current.createWorker(Lib.current.loaderInfo.bytes);
      var a = Worker.current.createMessageChannel(w),
        b = w.createMessageChannel(Worker.current);
      w.setSharedProperty("a", a);
      w.setSharedProperty("b", b);
      var n = 0, t0 = 0, max = 0, last = 0;
      var fr = 0;
      Lib.current.addEventListener("enterFrame", function(e) fr++);
      b.addEventListener("channelMessage", function(e) {
        while (b.messageAvailable) {
          b.receive();
          var now = Lib.getTimer();
          if (n == 0) t0 = now;
          else if (now - last > max) max = now - last;
          last = now;
          if (n++ < 50) a.send(n);
          else {
            haxe.Log.trace("50 round trips " + (now - t0) + " ms, longest " + max + ", frames " + fr, null);
          }
        }
      });
      w.start();
    } else {
      var a:MessageChannel = Worker.current.getSharedProperty("a"),
        b:MessageChannel = Worker.current.getSharedProperty("b");
      a.addEventListener("channelMessage", function(e) {
        while (a.messageAvailable)
          b.send(a.receive());
      });
      b.send(0);
    }
  }
}
