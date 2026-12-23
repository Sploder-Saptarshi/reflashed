// movie: swf=11.8 size=320:240 fps=30 defs=native-trace
import flash.system.*;
import flash.Lib;
import flash.utils.*;
import flash.concurrent.*;

class X {
  static function log(s:String)
    haxe.Log.trace(s, null);

  static function rec(n:Int):Int {
    return rec(n + 1) + 1;
  }

  static var bytes:ByteArray;

  static function mk(kind:String, ?p:Dynamic):Worker {
    var w = WorkerDomain.current.createWorker(bytes);
    w.setSharedProperty("kind", kind);
    w.setSharedProperty("out", w.createMessageChannel(Worker.current));
    w.setSharedProperty("p", p);
    return w;
  }

  static function wait(w:Worker):Dynamic
    return (w.getSharedProperty("out") : MessageChannel).receive(true);

  static function main() {
    bytes = Lib.current.loaderInfo.bytes;
    var c = Worker.current;
    if (c.isPrimordial) {
      var w = mk("rec");
      w.start();
      log("rec " + wait(w));
      w.terminate();
      w = mk("throw");
      w.start();
      log("throw " + wait(w));
      log("throw state " + w.state);
      w.terminate();
      w = mk("nest");
      w.start();
      log("nest " + wait(w));
      w.terminate();
      var ws = [for (i in 0...6) mk("sum", i)];
      for (w in ws)
        w.start();
      log("sums " + [for (w in ws) wait(w)].join(" "));
      for (w in ws)
        w.terminate();
      var sh = new ByteArray();
      untyped sh["shareable"] = true;
      sh.length = 8;
      w = mk("cas", sh);
      var w2 = mk("cas", sh);
      w.start();
      w2.start();
      wait(w);
      wait(w2);
      sh.endian = LITTLE_ENDIAN;
      sh.position = 0;
      log("cas " + sh.readInt());
      w.terminate();
      w2.terminate();
      sh.endian = BIG_ENDIAN;
      w = mk("flag", sh);
      sh.position = 4;
      sh.writeInt(0);
      w.start();
      var t = Lib.getTimer();
      do {
        sh.position = 4;
      } while (sh.readInt() == 0 && Lib.getTimer() - t < 5000);
      sh.position = 4;
      log("flag " + sh.readInt());
      w.terminate();
      w = mk("blockrecv");
      w.start();
      log("br " + wait(w));
      log("br term " + w.terminate());
      var big = new ByteArray();
      for (i in 0...300000)
        big.writeInt(i);
      w = mk("big", big);
      w.start();
      log("big " + wait(w));
      w.terminate();
      w = mk("gc");
      w.start();
      log("gc " + wait(w));
      w.terminate();
      var n = 0;
      for (i in 0...40) {
        w = mk("sum", 3);
        w.start();
        if (wait(w) == 4950 + 3) n++;
        w.terminate();
      }
      log("cycles " + n);
      log("workers " + WorkerDomain.current.listWorkers().length);
      try {
        var m = new Mutex();
        m.unlock();
      } catch (e:Dynamic)
        log("" + e);
      try {
        var m = new Mutex();
        new Condition(m).wait();
      } catch (e:Dynamic)
        log("" + e);
      try {
        w.start();
        log("restart ok");
      } catch (e:Dynamic)
        log("" + e);
      haxe.Timer.delay(function() log("end " + WorkerDomain.current.listWorkers().length), 200);
    } else {
      var out:MessageChannel = c.getSharedProperty("out"),
        p:Dynamic = c.getSharedProperty("p");
      switch ((c.getSharedProperty("kind") : String)) {
        case "rec": try {
            rec(0);
          } catch (e:Dynamic)
            out.send("" + e);
        case "throw":
          out.send("thrown");
          throw "oops";
        case "nest":
          var w = WorkerDomain.current.createWorker(bytes);
          w.setSharedProperty("kind", "sum");
          w.setSharedProperty("p", 7);
          var ch = w.createMessageChannel(c);
          w.setSharedProperty("out", ch);
          w.start();
          out.send("inner " + ch.receive(true));
        case "sum":
          var s = 0;
          for (i in 0...100)
            s += i;
          out.send(s + (p : Int));
        case "cas":
          var b:ByteArray = p;
          b.endian = LITTLE_ENDIAN;
          for (i in 0...20000) {
            while (true) {
              b.position = 0;
              var v = b.readInt();
              if (untyped b.atomicCompareAndSwapIntAt(0, v, v + 1) == v) break;
            }
          }
          out.send("ok");
        case "flag":
          var b:ByteArray = p;
          var t = Lib.getTimer();
          while (Lib.getTimer() - t < 50) {}
          b.position = 4;
          b.writeInt(77);
        case "blockrecv":
          var i = c.createMessageChannel(c);
          out.send("go");
          i.receive(true);
          out.send("no");
        case "big":
          var b:ByteArray = p;
          b.position = 0;
          var s = 0.;
          while (b.bytesAvailable > 0)
            s += b.readInt();
          out.send(s);
        case "gc":
          var l:Array<Dynamic> = [];
          var k = 0;
          for (i in 0...200000) {
            l[i % 1000] = {a: i, b: "s" + i, c: [i]};
            k += l[i % 1000].c[0] & 1;
          }
          out.send(k + " " + l[5].b);
      }
    }
  }
}
