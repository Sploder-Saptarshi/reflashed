// movie: swf=11.8 size=320:240 fps=30
import flash.media.*;

class Main {
  static function main() {
    T.start();
    T.guard(function() {
      var ms = Microphone.isSupported;
      var names = Microphone.names;
      T.check(names != null, 1);
      var m = Microphone.getMicrophone();
      if (m != null) {
        m.gain = 50;
        m.rate = 22;
        m.setSilenceLevel(10);
      }
      var cs = Camera.isSupported;
      var cn = Camera.names;
      T.check(cn != null, 2);
      var c = Camera.getCamera();
      if (c != null) c.setMode(160, 120, 15);
      var v = new Video(160, 120);
      if (c != null) v.attachCamera(c);
      flash.Lib.current.addChild(v);
      var ns = Microphone.getEnhancedMicrophone();
      T.check(true, 3);
      T.pass();
    });
  }
}
