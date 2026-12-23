// movie: swf=11.8 size=320:240 fps=30
import flash.events.*;
import flash.utils.*;

class Main {
  static var ticks = 0;
  static var frames = 0;
  static var tw = 0.;
  static var tmr = false;
  static var st = false;
  static var t0 = 0;
  static var sp:flash.display.Sprite;

  static function chk() {
    T.guard(function() {
      if (tmr && st && frames > 10) {
        T.check(ticks == 8 && Lib_getTimer() - t0 >= 200, 1);
        T.check(tw > 0.9 && sp.x > 99, 2);
        T.pass();
      }
    });
  }

  static function main() {
    T.start();
    T.guard(function() {
      t0 = Lib_getTimer();
      var t = new Timer(30, 8);
      t.addEventListener(TimerEvent.TIMER, function(_) {
        ticks++;
      });
      t.addEventListener(TimerEvent.TIMER_COMPLETE, function(_) {
        tmr = true;
        chk();
      });
      sp = T.rect(0xff0000, 0, 0, 10, 10);
      flash.Lib.current.addChild(sp);
      flash.Lib.current.stage.addEventListener(Event.ENTER_FRAME, function(_) {
        frames++;
        var p = Math.min(1, frames / 12);
        tw = 1 - Math.pow(1 - p, 3);
        sp.x = 100 * tw;
        chk();
      });
      untyped __global__["flash.utils.setTimeout"](function() {
        st = true;
        chk();
      }, 150);
      var iv:UInt = untyped __global__["flash.utils.setInterval"](function() {}, 20);
      untyped __global__["flash.utils.clearInterval"](iv);
      t.start();
    });
  }

  static function Lib_getTimer():Int {
    return flash.Lib.getTimer();
  }
}
