// movie: swf=11.8 size=320:240 fps=30
import flash.media.*;
import flash.events.*;
import flash.utils.ByteArray;

class Main {
  static function main() {
    T.start();
    T.guard(function() {
      var s = new Sound();
      var ph = 0.;
      s.addEventListener(SampleDataEvent.SAMPLE_DATA, function(e:SampleDataEvent) {
        for (i in 0...4096) {
          var v = Math.sin(ph) * 0.5;
          ph += 2 * Math.PI * 1000 / 44100;
          e.data.writeFloat(v);
          e.data.writeFloat(v);
        }
      });
      var ch = s.play();
      var st = new SoundTransform(0.5, 0.5);
      ch.soundTransform = st;
      SoundMixer.soundTransform = new SoundTransform(1);
      T.check(SoundMixer.bufferTime >= 0 && !SoundMixer.areSoundsInaccessible(), 1);
      var t = new flash.utils.Timer(200, 8);
      t.addEventListener(TimerEvent.TIMER_COMPLETE, function(_) {
        T.guard(function() {
          var ba = new ByteArray();
          SoundMixer.computeSpectrum(ba, true, 0);
          T.check(ba.length == 2048, 2);
          var ba2 = new ByteArray();
          SoundMixer.computeSpectrum(ba2, false, 0);
          T.check(ba2.length == 2048, 3);
          T.check(ch.leftPeak >= 0 && ch.rightPeak >= 0 && ch.soundTransform.volume == 0.5, 4);
          SoundMixer.stopAll();
          T.pass();
        });
      });
      t.start();
    });
  }
}
