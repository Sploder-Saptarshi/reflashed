// v=11.8
import flash.display.*; import flash.geom.*;
class Main { static function main() { T.start(); T.guard(function() {
  var s = new Sprite(); s.graphics.beginFill(0xff0000); s.graphics.drawRect(0, 0, 40, 40); s.graphics.endFill(); s.graphics.beginFill(0x0000ff); s.graphics.drawRect(10, 10, 20, 20); s.graphics.endFill();
  s.scale9Grid = new Rectangle(10, 10, 20, 20); s.width = 120; flash.Lib.current.addChild(s);
  var bd = new BitmapData(130, 50, false, 0xffffff); bd.draw(s);
  T.check(bd.getPixel(5, 20) == 0xff0000, 1); T.check(bd.getPixel(15, 20) == 0x0000ff, 2); T.check(bd.getPixel(100, 20) == 0x0000ff, 3); T.check(bd.getPixel(115, 20) == 0xff0000, 4);
  T.check(Math.abs(s.width - 120) < 1, 5); T.pass(); }); } }
