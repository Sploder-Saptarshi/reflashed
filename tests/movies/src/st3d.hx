// movie: swf=11.8 size=320:240 fps=12
class Main extends flash.display.Sprite {
  public function new() {
    super();
    graphics.beginFill(0xcc2222);
    graphics.drawRect(0, 0, 320, 240);
    graphics.endFill();
    var s3 = flash.Lib.current.stage.stage3Ds[0];
    s3.addEventListener(flash.events.Event.CONTEXT3D_CREATE, function(_) {
      graphics.clear();
      var ctx = s3.context3D;
      ctx.configureBackBuffer(320, 240, 0, false);
      ctx.clear(0.1, 0.6, 0.2, 1);
      ctx.present();
    });
    s3.addEventListener(flash.events.ErrorEvent.ERROR, function(_) {
      graphics.beginFill(0x2222cc);
      graphics.drawRect(0, 0, 320, 240);
      graphics.endFill();
    });
    s3.requestContext3D();
  }

  static function main() {
    flash.Lib.current.addChild(new Main());
  }
}
