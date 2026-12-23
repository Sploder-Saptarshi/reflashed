// movie: swf=32 size=400:400 fps=30
// The events, times and properties of a NetStream that plays a file next to the movie (a.flv: Sorenson and
// MP3; b.flv, c.mp4: H.264 and AAC; docs/HOWTO.md says how to make them), through a list of commands. Traces them, and
// stores them in the SharedObject "videoev", which the desktop projector leaves on disk to compare with.
class Videoev extends flash.display.Sprite {
  var ns:flash.net.NetStream;
  var v:flash.media.Video;
  var log:Array<String> = [];
  var t0:Int;
  var part = 0;
  var tf:flash.text.TextField;

  static function main() {
    flash.Lib.current.addChild(new Videoev());
  }

  function put(s:String) {
    s = part + " " + s;
    log.push(s);
    untyped __global__["trace"](s);
    tf.text = part + " " + log.length;
  }

  function st():String
    return "t=" + Math.round(ns.time * 10) / 10 + " " + v.videoWidth + "x" + v.videoHeight + " fps="
      + (ns.currentFPS > 0) + " bl=" + (ns.bufferLength > 0) + " loaded=" + (ns.bytesLoaded == ns.bytesTotal);

  function at(ms:Int, f:Void->Void) {
    haxe.Timer.delay(f, ms);
  }

  function open(name:String, buf:Float) {
    part++;
    if (ns != null) {
      ns.close();
      put("closed " + st());
    }
    var nc = new flash.net.NetConnection();
    nc.connect(null);
    ns = new flash.net.NetStream(nc);
    ns.bufferTime = buf;
    v.attachNetStream(ns);
    var c:Dynamic = {};
    for (k in [
      "onMetaData",
      "onPlayStatus",
      "onCuePoint",
      "onXMPData",
      "onImageData",
      "onTextData"
    ])
      Reflect.setField(c, k, function(o:Dynamic) {
        var a = [
          for (f in Reflect.fields(o)) if (f != "seekpoints"
            && f != "trackinfo"
            && f != "keyframes"
            && f != "times") f
            + ":"
            + Reflect.field(o, f)];
        a.sort(Reflect.compare);
        put(k + " " + a.join(" "));
      });
    ns.client = c;
    ns.addEventListener("netStatus", function(e:Dynamic) {
      var i = e.info;
      put(i.code + " " + i.level + (i.description != null ? " '" + i.description + "'" : "") + " " + st());
    });
    for (k in ["ioError", "asyncError", "securityError"])
      ns.addEventListener(k, function(e:Dynamic) put(k + " " + e.text));
    ns.play(name);
    put("play " + name + " " + st());
  }

  function new() {
    super();
    tf = new flash.text.TextField();
    addChild(tf);
    v = new flash.media.Video(320, 240);
    v.y = 30;
    addChild(v);
    var A = "a.flv", D = 9000;
    open(A, 0.1);
    at(D, function() {
      open(A, 2);
      at(700, function() {
        put("pause " + st());
        ns.pause();
      });
      at(1500, function() {
        put("resume " + st());
        ns.resume();
      });
    });
    at(2 * D, function() {
      open(A, 0.1);
      at(600, function() {
        ns.seek(1.5);
        put("seek 1.5 " + st());
      });
      at(1400, function() {
        ns.seek(0.5);
        put("seek .5 " + st());
      });
      at(2000, function() {
        ns.pause();
        ns.seek(1);
        put("pause+seek 1 " + st());
      });
      at(2600, function() {
        put("resume " + st());
        ns.resume();
      });
      at(5200, function() {
        ns.seek(0);
        put("seek 0 after the end " + st());
      });
    });
    at(3 * D, function() {
      open("missing.flv", 0.1);
    });
    at(3 * D + 2000, function() {
      open(A, 0.1);
      at(500, function() {
        ns.togglePause();
        put("toggle " + st());
      });
      at(900, function() {
        ns.togglePause();
        put("toggle " + st());
      });
      at(1300, function() {
        ns.play(A);
        put("play again " + st());
      });
      at(2000, function() {
        ns.seek(99);
        put("seek 99 " + st());
      });
    });
    at(4 * D + 2000, function() {
      open("b.flv", 0.1);
    });
    at(5 * D, function() {
      open("c.mp4", 0.1);
      at(1500, function() {
        ns.seek(0.5);
        put("seek .5 " + st());
      });
    });
    at(6 * D, function() {
      open(A, 5);
      at(1000, function() put("buffer time " + ns.bufferTime));
      at(6000, function() put("buffer time " + ns.bufferTime));
    });
    at(7 * D, function() {
      ns.close();
      put("end " + st());
      var so = flash.net.SharedObject.getLocal("videoev", "/");
      so.data.log = log.join("\n");
      so.flush();
      tf.text = "DONE";
    });
  }
}
