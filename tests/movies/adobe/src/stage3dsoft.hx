// movie: swf=13 size=400:400 fps=24 defs=fdb
// Stage3D's "software" render mode gives a context.
import flash.Lib;

class Main {
  static function main() {
    var s = Lib.current.stage.stage3Ds[0];
    s.addEventListener("context3DCreate", function(_) {
      Lib.trace("context " + (s.context3D != null));
      s.context3D.configureBackBuffer(100, 100, 0, true);
      s.context3D.clear(1, 0, 0);
      s.context3D.present();
      Lib.trace("presented");
    });
    s.addEventListener("error", function(e) Lib.trace("error " + e.text));
    s.requestContext3D("software");
  }
}
