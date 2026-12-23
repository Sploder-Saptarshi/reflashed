// movie: swf=11 size=320:240 fps=30
// Memory test: every frame allocates and frees a large BitmapData (4-6.5 MB) and ByteArray (4-8
// MB), System.gc() every 30 frames. The heap should stay flat; before the munmap fix every MMgc region
// released with munmap leaked. Centre turns green after 120 frames.
import flash.display.*;
import flash.events.Event;
import flash.utils.ByteArray;

class Main extends Sprite {
  var n = 0;

  public function new() {
    super();
    addEventListener(Event.ENTER_FRAME, tick);
  }

  function tick(_) {
    n++;
    var b = new BitmapData(1024, 1024 + (n % 7) * 64, true, 0xff00ff00);
    b.fillRect(b.rect, 0xff112233);
    b.dispose();
    var ba = new ByteArray();
    ba.length = (4 + n % 5) << 20;
    ba.writeInt(n);
    ba.clear();
    if (n % 30 == 0) flash.system.System.gc();
    graphics.clear();
    graphics.beginFill(n > 120 ? 0x22aa22 : 0x2222aa);
    graphics.drawRect(0, 0, 320, 240);
  }

  static function main() {
    flash.Lib.current.addChild(new Main());
  }
}
