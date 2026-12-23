// movie: swf=25 size=400:400 fps=24 defs=fdb
// Scripts that never end: error #1502 after 15 seconds, and the movie goes on. After #1502 in the same frame
// comes #1503, which cannot be caught.
class Main {
  static function main() {
    var k = 0;
    flash.Lib.current.addEventListener("enterFrame", function(_) {
      k++;
      if (k == 3) {
        trace("loop");
        try {
          while (true) {}
        } catch (e:Dynamic)
          trace("loop: " + e.errorID);
      }
      if (k == 7) {
        trace("twice");
        while (true)
          try {
            while (true) {}
          } catch (e:Dynamic)
            trace("caught: " + e.errorID);
      }
      if (k == 9) trace("end");
    });
  }
}
