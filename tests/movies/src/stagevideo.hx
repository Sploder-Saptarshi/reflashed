// movie: swf=32 size=400:400 fps=30
// StageVideo (a.flv, then b.flv in a second plane, with display list content above) next to the movie; events
// are traced and stored in the SharedObject "stagevideo".
class Stagevideo extends flash.display.Sprite {
  var log:Array<String> = [];
  var tf:flash.text.TextField;

  static var keep:Array<Dynamic> = [];

  static function main() {
    flash.Lib.current.addChild(new Stagevideo());
  }

  function put(s:String) {
    log.push(s);
    untyped __global__["trace"]("V " + s);
    var so = flash.net.SharedObject.getLocal("stagevideo", "/");
    so.data.log = log.join("\n");
    so.flush();
  }

  function sv(i:Int, f:String, r:flash.geom.Rectangle) {
    var s = flash.Lib.current.stage.stageVideos[i];
    put(i
      + " depth "
      + s.depth
      + " spaces "
      + s.colorSpaces.join(",")
      + " zoom "
      + s.zoom
      + " pan "
      + s.pan
      + " vp "
      + s.viewPort);
    var nc = new flash.net.NetConnection();
    nc.connect(null);
    var ns = new flash.net.NetStream(nc);
    keep.push(ns);
    ns.client = {};
    s.addEventListener("renderState",
      function(e:Dynamic) put(i
        + " state "
        + e.status
        + " "
        + e.colorSpace
        + " "
        + s.videoWidth
        + "x"
        + s.videoHeight));
    ns.addEventListener("netStatus", function(e:Dynamic) put(i + " " + e.info.code));
    s.viewPort = r;
    s.attachNetStream(ns);
    ns.play(f);
    haxe.Timer.delay(function() {
      ns.pause();
    }, 1500);
    haxe.Timer.delay(function() {
      ns.seek(1);
    }, 2000);
    return s;
  }

  function new() {
    super();
    var sg = flash.Lib.current.stage;
    sg.scaleMode = NO_SCALE;
    sg.align = TOP_LEFT;
    graphics.beginFill(0xff0000, .5);
    graphics.drawCircle(150, 150, 60);
    tf = new flash.text.TextField();
    tf.text = "above the video";
    tf.x = 60;
    tf.y = 60;
    addChild(tf);
    sg.addEventListener("stageVideoAvailability", function(e:Dynamic) {
      put("availability " + e.availability + " " + sg.stageVideos.length);
      if (sg.stageVideos.length > 0 && keep.length == 0) {
        var a = sv(0, "a.flv", new flash.geom.Rectangle(20, 20, 320, 240));
        haxe.Timer.delay(function() {
          a.zoom = new flash.geom.Point(2, 2);
          a.pan = new flash.geom.Point(.5, -.5);
          put("zoomed");
        }, 5000);
        haxe.Timer.delay(function() {
          if (sg.stageVideos.length > 1) {
            var b = sv(1, "b.flv", new flash.geom.Rectangle(200, 200, 180, 180));
            b.depth = 5;
          }
        }, 8000);
      }
    });
  }
}
