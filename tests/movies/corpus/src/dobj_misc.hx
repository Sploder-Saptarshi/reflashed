// movie: swf=11.8 size=320:240 fps=30
import flash.display.*;
import flash.events.*;
import flash.geom.*;

class Main {
  static function main() {
    T.start();
    T.guard(function() {
      var root = new Sprite();
      flash.Lib.current.addChild(root);
      var a = T.rect(0xff0000, 0, 0, 50, 50);
      a.name = "a";
      var b = T.rect(0x00ff00, 25, 25, 50, 50);
      b.name = "b";
      root.addChild(a);
      root.addChildAt(b, 0);
      T.check(root.getChildIndex(a) == 1 && root.getChildByName("b") == b && root.contains(a), 1);
      root.swapChildren(a, b);
      T.check(root.getChildAt(0) == a, 2);
      T.check(root.getObjectsUnderPoint(new Point(30, 30)).length == 2 && a.hitTestPoint(10, 10, true), 3);
      a.x = 10;
      a.rotation = 45;
      var bd = a.getBounds(root);
      T.check(bd.width > 60, 4);
      var gp = a.localToGlobal(new Point(1, 1));
      T.check(a.globalToLocal(gp).x > 0.9 && a.globalToLocal(gp).x < 1.1, 5);
      a.transform.colorTransform = new ColorTransform(0, 1, 1, 1, 100);
      T.check(a.transform.colorTransform.redOffset == 100, 6);
      var order = "";
      root.addEventListener("cust", function(e:Event) order += "B", false);
      flash.Lib.current.addEventListener("cust", function(e:Event) order += "C", true);
      a.addEventListener("cust", function(e:Event) order += "T");
      a.dispatchEvent(new Event("cust", true));
      T.check(order == "CTB", 7);
      var md = 0;
      a.addEventListener(MouseEvent.CLICK, function(e:MouseEvent) {
        md++;
        T.check(e.localX == 3 && e.bubbles, 8);
      });
      a.dispatchEvent(new MouseEvent(MouseEvent.CLICK, true, false, 3, 3));
      T.check(md == 1, 9);
      var kd = 0;
      flash.Lib.current.stage.addEventListener(KeyboardEvent.KEY_DOWN,
        function(e:KeyboardEvent) kd = e.keyCode);
      flash.Lib.current.stage.dispatchEvent(new KeyboardEvent(KeyboardEvent.KEY_DOWN, true, false, 0, 65));
      T.check(kd == 65, 10);
      var mc = new MovieClip();
      mc.addFrameScript(0, function() {});
      T.d(mc.totalFrames);
      T.d(mc.currentFrame);
      T.check(mc.totalFrames == 1 && mc.currentFrame == 0,
        11); // native: currentFrame is 0 for a MovieClip that was never added to the stage
      var sb = new SimpleButton(T.rect(1, 0, 0, 20, 20), T.rect(2, 0, 0, 20, 20), T.rect(3, 0, 0, 20, 20),
        T.rect(4, 0, 0, 20, 20));
      root.addChild(sb);
      sb.enabled = false;
      var sh = new Shape();
      sh.graphics.beginFill(0);
      sh.graphics.drawRect(0, 0, 5, 5);
      root.addChild(sh);
      root.removeChild(sh);
      T.check(sh.parent == null, 12);
      var m = new Matrix();
      m.scale(2, 3);
      m.rotate(.5);
      var inv = m.clone();
      inv.invert();
      var pt = inv.transformPoint(m.transformPoint(new Point(4, 5)));
      T.check(Math.abs(pt.x - 4) < .01, 13);
      var r = new Rectangle(0, 0, 10, 10);
      T.check(r.intersects(new Rectangle(5, 5, 10, 10)) && r.union(new Rectangle(20, 20, 1, 1)).width == 21,
        14);
      var l = new Loader();
      T.check(l.contentLoaderInfo != null, 15);
      var bmp = new Bitmap(new BitmapData(10, 10, true, 0), PixelSnapping.ALWAYS, true);
      root.addChild(bmp);
      bmp.rotation = 10;
      root.stage.invalidate();
      T.pass();
    });
  }
}
