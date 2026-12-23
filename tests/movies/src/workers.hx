// movie: swf=11.8 size=320:240 fps=30 defs=native-trace
import flash.Lib;
import flash.events.*;
import flash.system.*;
import flash.utils.*;
import flash.net.*;
import flash.concurrent.*;

class Main {
  static function log(s:Dynamic)
    untyped __global__["trace"](s);

  static function main() {
    if (Worker.current.isPrimordial) prim();
    else
      work();
  }

  static function prim() {
    log("supported "
      + Worker.isSupported
      + " "
      + Mutex.isSupported
      + " "
      + Condition.isSupported
      + " state "
      + Worker.current.state);
    var dom = WorkerDomain.current,
      w = dom.createWorker(Lib.current.loaderInfo.bytes);
    var to = Worker.current.createMessageChannel(w),
      from = w.createMessageChannel(Worker.current);
    var sh = new ByteArray();
    untyped sh["shareable"] = true;
    sh.length = 4096;
    var mu = new Mutex(), cmu = new Mutex(), co = new Condition(cmu);
    w.setSharedProperty("in", to);
    w.setSharedProperty("out", from);
    w.setSharedProperty("sh", sh);
    w.setSharedProperty("mu", mu);
    w.setSharedProperty("cmu", cmu);
    w.setSharedProperty("co", co);
    w.setSharedProperty("n", 42);
    w.setSharedProperty("s", "héllo");
    w.setSharedProperty("o", {a: [1, 2, 3], b: true});
    w.addEventListener("workerState", function(e) {
      log("state event " + w.state);
      if ("" + w.state == "terminated") log("list " + dom.listWorkers().length);
    });
    var frames = 0;
    Lib.current.addEventListener("enterFrame", function(e) frames++);
    from.addEventListener("channelMessage", function(e) {
      while (from.messageAvailable) {
        var m:Dynamic = from.receive();
        log("main got " + m);
        if (m == "ready") {
          to.send("one");
          to.send({x: 1.5, y: ["z"]});
          to.send(7);
          var b = new ByteArray();
          b.writeUTF("bytes");
          to.send(b);
          to.send("end");
          frames = 0;
        }
        if (m == "loop done") {
          sh.position = 0;
          log("shared " + sh.readInt() + " " + (frames > 3));
          mu.lock();
          to.send("lock");
          later(function() {
            sh.position = 8;
            log("before unlock " + sh.readInt());
            mu.unlock();
          }, 100);
        }
        if (m == "locked") {
          cmu.lock();
          log("timed wait " + co.wait(50));
          to.send("cond");
          log("cond wait " + co.wait());
          sh.position = 12;
          log("cond value " + sh.readInt());
          cmu.unlock();
          to.send("url");
        }
        if (m == "url done") {
          log("blocking");
          to.send("echo");
          log("blocked got " + from.receive(true));
          to.send("spin");
          later(function() {
            log("terminate " + w.terminate());
            log("state " + w.state);
          }, 300);
        }
      }
    });
    w.start();
    log("started " + w.state + " " + dom.listWorkers().length);
  }

  static function later(f:Void->Void, ms:Int) {
    var t = new Timer(ms, 1);
    t.addEventListener("timer", function(e) f());
    t.start();
  }

  static function work() {
    var c = Worker.current,
      inn:MessageChannel = c.getSharedProperty("in"),
      out:MessageChannel = c.getSharedProperty("out"),
      sh:ByteArray = c.getSharedProperty("sh");
    var mu:Mutex = c.getSharedProperty("mu"),
      cmu:Mutex = c.getSharedProperty("cmu"),
      co:Condition = c.getSharedProperty("co");
    log("worker "
      + c.isPrimordial
      + " "
      + c.state
      + " "
      + c.getSharedProperty("n")
      + " "
      + c.getSharedProperty("s")
      + " "
      + haxe.Json.stringify(c.getSharedProperty("o"))
      + " "
      + untyped sh["shareable"]
        + " "
        + c.getSharedProperty("none")
        + " stage "
        + (Lib.current.stage != null)
        + " "
        + (Lib.current.stage != null ? "" + Lib.current.stage.frameRate : ""));
    out.send("ready");
    while (true) {
      var m:Dynamic = inn.receive(true);
      if (untyped __is__(m, ByteArray)) {
        var b:ByteArray = m;
        log("w bytes " + b.readUTF());
        continue;
      }
      log("w got " + haxe.Json.stringify(m));
      if (m == "end") break;
    }
    var x = 0;
    var t = Lib.getTimer();
    while (Lib.getTimer() - t < 500)
      x++;
    sh.position = 0;
    sh.writeInt(x > 1000 ? 1234 : 0);
    out.send("loop done");
    var k = 0;
    var tm = new Timer(20, 3);
    tm.addEventListener("timer", function(e) {
      k++;
    });
    tm.addEventListener("timerComplete", function(e) log("w timer " + k));
    tm.start();
    var fr = 0;
    var ff = null;
    ff = function(e) {
      if (++fr == 5) {
        log("w frames");
        Lib.current.removeEventListener("enterFrame", ff);
      }
    };
    Lib.current.addEventListener("enterFrame", ff);
    inn.addEventListener("channelMessage", function(e) {
      while (inn.messageAvailable) {
        var m:String = inn.receive();
        log("w ev " + m);
        if (m == "lock") {
          log("try " + mu.tryLock());
          sh.position = 8;
          sh.writeInt(5);
          mu.lock();
          log("w locked");
          mu.unlock();
          out.send("locked");
        }
        if (m == "cond") {
          cmu.lock();
          sh.position = 12;
          sh.writeInt(99);
          co.notify();
          cmu.unlock();
        }
        if (m == "url") {
          var l = new URLLoader();
          l.addEventListener("complete", function(e) {
            log("w loaded " + l.data);
            out.send("url done");
          });
          l.addEventListener("ioError", function(e) {
            log("w io");
            out.send("url done");
          });
          l.addEventListener("securityError", function(e) {
            log("w sec");
            out.send("url done");
          });
          l.load(new URLRequest("d.txt"));
        }
        if (m == "echo") {
          t = Lib.getTimer();
          while (Lib.getTimer() - t < 30) {};
          out.send("echoed");
        }
        if (m == "spin") while (true) {}
      }
    });
  }
}
