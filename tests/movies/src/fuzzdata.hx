// movie: swf=25 size=300:200 fps=24 defs=fdb
// Reads a file given by FlashVars `f` (kind `k`) in every way that fits; tests/fuzz/files.ts serves damaged
// ones (--data).
import flash.Lib;
import flash.display.*;
import flash.events.*;
import flash.media.*;
import flash.net.*;
import flash.utils.*;

class Main {
  static function t(s:String, f:Void->Dynamic) {
    try {
      trace(s + " " + f());
    } catch (e:Dynamic) {
      trace(s + " threw " + Type.getClassName(Type.getClass(e)));
    }
  }

  static function all(o:EventDispatcher, s:String)
    for (n in ["complete", "ioError", "securityError", "init", "asyncError", "netStatus", "id3"])
      o.addEventListener(n,
        function(e:Dynamic) trace(s + " " + n + (n == "netStatus" ? " " + e.info.code : "")));

  static function main() {
    var p = Lib.current.loaderInfo.parameters,
      f:String = Reflect.field(p, "f"),
      k:String = Reflect.field(p, "k");
    var u = new URLLoader();
    u.dataFormat = URLLoaderDataFormat.BINARY;
    all(u, "url");
    u.load(new URLRequest(f));
    u.addEventListener("complete", function(_) {
      var b:ByteArray = u.data;
      if (k == "pic" || k == "swf") {
        var l = new Loader();
        all(l.contentLoaderInfo, "bytes");
        Lib.current.addChild(l);
        t("loadBytes", function() {
          l.loadBytes(b);
          return 0;
        });
        var m = new Loader();
        all(m.contentLoaderInfo, "load");
        Lib.current.addChild(m);
        m.x = 150;
        m.load(new URLRequest(f));
        l.contentLoaderInfo.addEventListener("complete", function(_) t("draw", function() {
          var d = new BitmapData(50, 50);
          d.draw(l);
          return d.width;
        }));
      }
      if (k == "mp3") {
        var s = new Sound();
        all(s, "sound");
        s.load(new URLRequest(f));
        t("play", function() {
          s.play();
          return 0;
        });
        t("extract", function() {
          var o = new ByteArray();
          return s.extract(o, 4096);
        });
        t("compressed", function() {
          var z = new Sound();
          z.loadCompressedDataFromByteArray(b, b.length);
          z.play(500);
          return z.length > 0;
        });
        t("pcm", function() {
          var z = new Sound();
          b.position = 0;
          z.loadPCMFromByteArray(b, b.length >> 3);
          z.play();
          return z.length > 0;
        });
      }
      if (k == "video") {
        var c = new NetConnection();
        c.connect(null);
        var n = new NetStream(c);
        all(n, "stream");
        n.client = {onMetaData: function(_) trace("meta")};
        var v = new Video();
        Lib.current.addChild(v);
        v.attachNetStream(n);
        n.play(f);
        haxe.Timer.delay(function() t("seek", function() {
          n.seek(1);
          return 0;
        }), 200);
        t("append", function() {
          var a = new NetStream(c);
          all(a, "append");
          a.client = {};
          a.play(null);
          a.appendBytes(b);
          return 0;
        });
      }
      if (k == "data") {
        for (alg in ["zlib", "deflate", "lzma"])
          t(alg, function() {
            var c = new ByteArray();
            c.writeBytes(b);
            c.uncompress(cast alg);
            return c.length;
          });
        for (enc in [0, 3])
          t("amf" + enc, function() {
            b.position = 0;
            b.objectEncoding = cast enc;
            var o:Dynamic = b.readObject();
            return Type.typeof(o);
          });
        t("utf", function() {
          b.position = 0;
          return b.readUTFBytes(b.length).length;
        });
        t("multibyte", function() {
          b.position = 0;
          return b.readMultiByte(b.length, "shift_jis").length;
        });
        t("text", function() {
          b.position = 0;
          var x = new flash.text.TextField();
          x.multiline = true;
          x.htmlText = b.readUTFBytes(b.length);
          Lib.current.addChild(x);
          return x.numLines > 0;
        });
        t("css", function() {
          b.position = 0;
          var x = new flash.text.StyleSheet();
          x.parseCSS(b.readUTFBytes(b.length));
          return x.styleNames.length >= 0;
        });
        t("xml", function() {
          b.position = 0;
          return new flash.xml.XML(b.readUTFBytes(b.length)).toXMLString().length;
        });
        t("json", function() {
          b.position = 0;
          return untyped __global__["JSON"].parse(b.readUTFBytes(b.length)) != null;
        });
        t("regexp", function() {
          b.position = 0;
          var s = b.readUTFBytes(60);
          return new flash.utils.RegExp(s, "g").exec("abc abc 123") != null;
        });
        t("shader", function() {
          b.position = 0;
          var s = new Shader();
          s.byteCode = b;
          return s.data != null;
        });
      }
    });
  }
}
