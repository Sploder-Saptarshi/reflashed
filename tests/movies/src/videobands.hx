// movie: swf=11.8 size=128:540 fps=30
// Six pictures 540 rows high, which reflashed_mt.wasm converts to RGB in bands of an odd number of rows
@:file("assets/v_flv1_540.flv") class Flv extends flash.utils.ByteArray {}

class Main extends flash.display.Sprite {
  var frames = 0;

  public function new() {
    super();
    var connection = new flash.net.NetConnection();
    connection.connect(null);
    var stream = new flash.net.NetStream(connection);
    stream.client = {onMetaData: function(_) {}};
    var video = new flash.media.Video(128, 540);
    addChild(video);
    video.attachNetStream(stream);
    stream.play(null);
    stream.appendBytes(new Flv());
    stream.appendBytesAction(flash.net.NetStreamAppendBytesAction.END_SEQUENCE);
    addEventListener(flash.events.Event.ENTER_FRAME, function(_) {
      if (++frames == 60) untyped __global__["trace"]("shown");
    });
  }

  static function main() {
    flash.Lib.current.addChild(new Main());
  }
}
