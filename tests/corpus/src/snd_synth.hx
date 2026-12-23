// movie: swf=11.8 size=320:240 fps=30
import flash.media.*;
import flash.events.*;

class Main {
  static function main() {
    T.start();
    T.guard(function() {
      var s = new Sound();
      var n = 0;
      var ph = 0.;
      s.addEventListener(SampleDataEvent.SAMPLE_DATA, function(e:SampleDataEvent) {
        n++;
        for (i in 0...2048) {
          var v = Math.sin(ph) * 0.4;
          ph += 2 * Math.PI * 440 / 44100;
          e.data.writeFloat(v);
          e.data.writeFloat(v);
        }
      });
      var ch = s.play(0, 0, new SoundTransform(0.8, -0.2));
      T.check(ch != null, 1);
      var t = new flash.utils.Timer(100, 12);
      t.addEventListener(TimerEvent.TIMER_COMPLETE, function(_) {
        T.guard(function() {
          T.check(n >= 3, 2);
          T.check(ch.position > 100, 3);
          ch.stop();
          T.pass();
        });
      });
      t.start();
    });
  }
}
