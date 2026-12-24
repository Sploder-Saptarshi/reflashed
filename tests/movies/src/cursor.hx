// movie: swf=11.8 size=320:240 fps=30
// Mouse.registerCursor: a two-frame bitmap cursor, then unregister (back to auto); each step is traced
import flash.display.BitmapData;
import flash.geom.Point;
import flash.ui.Mouse;
import flash.ui.MouseCursorData;

class Main {
  static function bmp(c:Int) {
    var b = new BitmapData(16, 16, true, 0);
    b.fillRect(new flash.geom.Rectangle(4, 4, 8, 8), c);
    return b;
  }

  static function main() {
    var d = new MouseCursorData();
    var v = new flash.Vector<BitmapData>();
    v.push(bmp(0xffff0000));
    v.push(bmp(0x8000ff00));
    d.data = v;
    d.hotSpot = new Point(8, 6);
    d.frameRate = 2;
    flash.Lib.trace("native " + Mouse.supportsNativeCursor);
    Mouse.registerCursor("mine", d);
    Mouse.cursor = "mine";
    flash.Lib.trace("cursor " + Mouse.cursor);
    try {
      Mouse.cursor = "nobody";
    } catch (e:flash.errors.ArgumentError) {
      flash.Lib.trace("error " + e.errorID + " cursor " + Mouse.cursor);
    }
    var s = flash.Lib.current.stage, n = 0;
    s.addEventListener("click", function(_) {
      n++;
      if (n == 1) Mouse.hide();
      else if (n == 2) Mouse.show();
      else {
        Mouse.unregisterCursor("mine");
        flash.Lib.trace("after " + Mouse.cursor);
      }
    });
  }
}
