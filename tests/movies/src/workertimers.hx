// movie: swf=11.8 size=320:240 fps=30 defs=native-trace
import flash.system.*;
import flash.Lib;
import flash.utils.*;

class T {
  static function main() {
    var p = Worker.current.isPrimordial, who = p ? "main " : "worker ";
    if (p) {
      var w = WorkerDomain.current.createWorker(Lib.current.loaderInfo.bytes);
      w.start();
    }
    var t0 = Lib.getTimer(), fr = 0, k = 0;
    Lib.current.addEventListener("enterFrame", function(e) fr++);
    var tm = new Timer(20, 0);
    tm.addEventListener("timer", function(e) {
      k++;
      if (Lib.getTimer() - t0 > 2000) {
        tm.stop();
        haxe.Log.trace(who + "frames " + fr + " timers " + k, null);
      }
    });
    tm.start();
  }
}
