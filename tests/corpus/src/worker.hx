// movie: swf=11.8 size=320:240 fps=30
import flash.system.*;
import flash.events.*;
import flash.display.Sprite;
import flash.concurrent.*;

class Main {
  static function main() {
    T.start();
    T.guard(function() {
      if (!Worker.isSupported) {
        T.pass();
        return;
      }
      if (Worker.current.isPrimordial) {
        var w = WorkerDomain.current.createWorker(flash.Lib.current.loaderInfo.bytes);
        var mc = Worker.current.createMessageChannel(w);
        var back = w.createMessageChannel(Worker.current);
        w.setSharedProperty("tochild", mc);
        w.setSharedProperty("toparent", back);
        back.addEventListener(Event.CHANNEL_MESSAGE, function(_) {
          T.guard(function() {
            var m = back.receive();
            T.check(m == "child-ok", 1);
            T.pass();
          });
        });
        w.addEventListener(Event.WORKER_STATE, function(_) {
          if (w.state == WorkerState.RUNNING) mc.send("go");
        });
        w.start();
      } else {
        var tc:MessageChannel = Worker.current.getSharedProperty("tochild");
        var tp:MessageChannel = Worker.current.getSharedProperty("toparent");
        tc.addEventListener(Event.CHANNEL_MESSAGE, function(_) {
          tc.receive();
          tp.send("child-ok");
        });
      }
    });
  }
}
