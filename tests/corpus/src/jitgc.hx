// movie: swf=11.8 size=320:240 fps=30
// JIT + GC stress (not in the pass corpus list): long-running JIT loops (re-entered mid-loop by
// the JIT) that allocate heavily while the objects they keep are reachable only from locals (MMgc's
// conservative stack scan must see them).
class N {
  public var v:Int;
  public var next:N;
  public var pad:Array<Int>;

  public function new(v:Int, n:N) {
    this.v = v;
    next = n;
    pad = [v, v + 1];
  }
}

class Main {
  static function run():Bool {
    var head:N = null, junk = 0;
    for (i in 0...400000) {
      var t = new N(i, null);
      junk += t.pad[1] - t.v;
      if (i % 50 == 0) head = new N(i, head);
      var s = "x" + i;
      junk += s.length & 1;
    }
    var c = 0, p = head, ok = true, want = 399950;
    while (p != null) {
      if (p.v != want || p.pad[1] != want + 1) ok = false;
      want -= 50;
      c++;
      p = p.next;
    }
    return ok && c == 8000 && junk >= 400000;
  }

  static function main() {
    T.start();
    T.guard(function() {
      for (r in 0...3)
        T.check(run(), 1 + r);
      T.pass();
    });
  }
}
