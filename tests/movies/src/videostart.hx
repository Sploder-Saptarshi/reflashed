// movie: swf=11.8 size=320:240 fps=30
// Plays videostart.flv and reports how many of its pictures were decoded after half a second

class Main extends flash.display.Sprite {
  static function main() {
    var connection = new flash.net.NetConnection();
    connection.connect(null);
    var stream = new flash.net.NetStream(connection);
    stream.client = {};
    var video = new flash.media.Video(320, 240);
    video.attachNetStream(stream);
    var root = flash.Lib.current;
    root.addChild(video);
    stream.play("videostart.flv");

    function look(_) {
      if (stream.time >= 0.5) {
        root.removeEventListener("enterFrame", look);
        report("pictures " + stream.decodedFrames);
        report("end");
      }
    }

    root.addEventListener("enterFrame", look);
  }

  static function report(line:String) {
    untyped __global__["trace"](line);
  }
}
