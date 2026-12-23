// movie: swf=11.8 size=320:240 fps=30
import flash.system.*;

/** The first frame's code waits for a worker, before the page could know that there is one. */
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
        var back = w.createMessageChannel(Worker.current);
        w.setSharedProperty("back", back);
        w.start();
        T.check(back.receive(true) == "hello", 1);
        T.pass();
      } else {
        var back:MessageChannel = Worker.current.getSharedProperty("back");
        back.send("hello");
      }
    });
  }
}
