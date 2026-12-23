// movie: swf=32 size=400:400 fps=30
// The rest of the video API next to the movie's a.flv, b.flv and c.mp4 (see videoev.hx): StageVideo and
// VideoTexture availability, BitmapData.draw of a Video, clear, smoothing, step, appendBytes, seeks in
// H.264/AAC. Traces lines and stores them in the SharedObject "videoapi".
import flash.utils.ByteArray;
import flash.net.NetStream;
import flash.display.BitmapData;

class Videoapi extends flash.display.Sprite {
  var ns:NetStream;
  var v:flash.media.Video;
  var log:Array<String> = [];
  var part = 0;
  var tf:flash.text.TextField;

  static function main() {
    flash.Lib.current.addChild(new Videoapi());
  }

  function put(s:String) {
    s = part + " " + s;
    log.push(s);
    untyped __global__["trace"](s);
    tf.text = part + " " + log.length;
  }

  function tryit(n:String, f:Void->Dynamic) {
    var r:Dynamic;
    try
      r = f()
    catch (e:Dynamic)
      r = "throws " + e;
    put(n + ": " + r);
  }

  function at(ms:Int, f:Void->Void)
    haxe.Timer.delay(f, ms);

  function st():String
    return "t=" + Math.round(ns.time * 10) / 10 + " " + v.videoWidth + "x" + v.videoHeight;

  function shot(n:String)
    tryit(n, function() {
      var b = new BitmapData(80, 60, true, 0x80ff0000);
      var m = new flash.geom.Matrix();
      m.scale(.25, .25);
      b.draw(v, m);
      var o = [
        for (p in [[10, 10], [40, 10], [70, 10], [5, 50], [40, 30], [75, 55]])
          StringTools.hex(b.getPixel32(p[0], p[1]), 8)
      ];
      return st() + " " + o.join(" ");
    });

  function open(name:String) {
    part++;
    if (ns != null) ns.close();
    var nc = new flash.net.NetConnection();
    nc.connect(null);
    ns = new NetStream(nc);
    v.attachNetStream(ns);
    ns.client = {onMetaData: function(o:Dynamic) {
      put("meta " + o.duration);
    }, onPlayStatus: function(o:Dynamic) {
      put("status " + o.code);
    }, onSeekPoint: function(o:Dynamic) {
      put("seekpoint " + o);
    }};
    ns.addEventListener("netStatus", function(e:Dynamic) put(e.info.code + " " + st()));
    ns.play(name);
    put("play " + name);
  }

  function seeks(f:String) {
    open(f);
    at(700, function() {
      ns.pause();
      shot("paused");
    });
    var ts = [2.0, 1.0, 0.0, 1.5, 2.9];
    for (i in 0...ts.length) {
      at(1000 + i * 500, function() {
        ns.seek(ts[i]);
        put("seek " + ts[i]);
      });
      at(1400 + i * 500, function() shot("at"));
    }
    at(3600, function() {
      ns.seek(1);
      ns.resume();
    });
    at(4200, function() shot("moving"));
  }

  function new() {
    super();
    tf = new flash.text.TextField();
    addChild(tf);
    v = new flash.media.Video(320, 240);
    v.y = 30;
    addChild(v);
    var sg = flash.Lib.current.stage;
    tryit("stageVideos", function() return sg.stageVideos.length);
    sg.addEventListener("stageVideoAvailability", function(e:Dynamic) put("availability " + e.availability));
    tryit("videoTexture", function() return untyped flash.display3D.Context3D.supportsVideoTexture);
    tryit("smoothing", function() {
      var a = v.smoothing;
      v.smoothing = true;
      return a + " " + v.smoothing + " " + v.deblocking;
    });
    shot("empty");
    seeks("a.flv");
    at(7000, function() seeks("b.flv"));
    at(14000, function() seeks("c.mp4"));
    at(21000, function() {
      open("a.flv");
      at(1000, function() {
        ns.pause();
        shot("paused");
        v.clear();
        shot("cleared");
      });
      at(1300, function() {
        tryit("step", function() {
          ns.step(3);
          return "ok";
        });
      });
      at(1700, function() {
        shot("stepped");
        v.attachNetStream(null);
        shot("detached");
        v.attachNetStream(ns);
        shot("attached");
      });
      at(2000, function() {
        ns.close();
        shot("closed");
      });
      for (k in [
        "inBufferSeek",
        "backBufferTime",
        "backBufferLength",
        "bufferTimeMax",
        "maxPauseBufferTime",
        "checkPolicyFile",
        "liveDelay",
        "decodedFrames",
        "useHardwareDecoder",
        "videoCodec",
        "audioCodec",
        "objectEncoding",
        "dataReliable",
        "useJitterBuffer",
        "videoStreamSettings",
        "farID",
        "client"
      ])
        if (k != "client") tryit(k, function() return Reflect.getProperty(ns, k));
      tryit("info", function() {
        var i = ns.info;
        return i.droppedFrames + " " + i.isLive + " " + i.byteCount + " " + i.resourceName;
      });
    });
    at(24000, function() {
      var l = new flash.net.URLLoader();
      l.dataFormat = flash.net.URLLoaderDataFormat.BINARY;
      l.addEventListener("complete", function(_) {
        var d:ByteArray = l.data;
        open(null);
        tryit("appendBytes", function() {
          ns.appendBytesAction("resetBegin");
          ns.appendBytes(d);
          return "ok";
        });
        at(1000, function() {
          shot("append");
          ns.pause();
        });
        at(1300, function() shot("append paused"));
        at(1500, function() ns.resume());
        at(3500, function() {
          ns.appendBytesAction("endSequence");
          put("end sequence");
        });
        at(4500, function() {
          ns.seek(0);
          put("seek");
          ns.appendBytesAction("resetBegin");
          ns.appendBytes(d);
        });
        at(5500, function() shot("again"));
      });
      l.load(new flash.net.URLRequest("a.flv"));
    });
    at(31000, function() {
      part++;
      ns.close();
      put("end");
      var so = flash.net.SharedObject.getLocal("videoapi", "/");
      so.data.log = log.join("\n");
      so.flush();
      tf.text = "DONE";
    });
  }
}
