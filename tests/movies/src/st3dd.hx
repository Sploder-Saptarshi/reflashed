// movie: swf=11.8 size=320:240 fps=12
// diagnostic: row of squares = status bits (white=0 / dark=1); row 2 = errorID bits
class Main extends flash.display.Sprite {
  var bits = [];

  function sq(i:Int, row:Int, on:Bool) {
    graphics.beginFill(on ? 0x111111 : 0xdddddd);
    graphics.drawRect(4 + i * 18, 4 + row * 20, 14, 14);
    graphics.endFill();
  }

  public function new() {
    super();
    var s = flash.Lib.current.stage;
    var n = s.stage3Ds.length;
    sq(0, 0, true);
    sq(1, 0, n > 0);
    sq(2, 0, n > 1);
    var s3 = s.stage3Ds[0];
    sq(3, 0, s3 != null);
    sq(4, 0, s3 != null && s3.context3D != null);
    s3.addEventListener(flash.events.Event.CONTEXT3D_CREATE, function(_) {
      sq(5, 0, true);
      var ctx = s3.context3D;
      sq(6, 0, ctx != null);
      try {
        new flash.net.URLLoader().load(new flash.net.URLRequest('http://localhost/DI/'
          + StringTools.urlEncode(ctx.driverInfo)));
      } catch (e:Dynamic) {}
      sq(7, 0, ctx.driverInfo.indexOf("Software") >= 0);
      sq(8, 0, ctx.driverInfo.indexOf("OpenGL") >= 0 || ctx.driverInfo.indexOf("Direct") >= 0);
      sq(9, 0, ctx.driverInfo.indexOf("Disabled") >= 0);
      graphics.beginFill(0x2222cc);
      graphics.drawRect(0, 100, 20, 20);
      graphics.endFill();
      ctx.configureBackBuffer(320, 240, 0, false);
      ctx.clear(0.1, 0.6, 0.2, 1);
      ctx.present();
    });
    s3.addEventListener(flash.events.ErrorEvent.ERROR, function(e:flash.events.ErrorEvent) {
      sq(10, 0, true);
      for (i in 0...12)
        sq(i, 1, ((e.errorID >> i) & 1) == 1);
    });
    s3.requestContext3D();
    var f = 0;
    addEventListener(flash.events.Event.ENTER_FRAME, function(_) {
      f++;
      if (f == 36) sq(11, 0, true);
    });
  }

  static function main() {
    flash.Lib.current.addChild(new Main());
  }
}
