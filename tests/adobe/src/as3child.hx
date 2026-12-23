// movie: swf=11 size=400:400 fps=24 defs=fdb
// Loaded over level 0 by an AS2 movie (as2loader.swf): needs a Stage and frames.
import flash.Lib;

class Main {
  static var n = 0;

  static function main() {
    var m = Lib.current;
    Lib.trace("main "
      + m.stage
      + " "
      + (m.parent == m.stage)
      + " "
      + m.loaderInfo.loader
      + " "
      + m.stage.stageWidth
      + " "
      + m.stage.numChildren);
    m.addEventListener("enterFrame", function(_) if (n++ < 3) Lib.trace("frame " + n));
  }
}
