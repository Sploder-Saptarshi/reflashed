// movie: swf=25 size=400:400 fps=24 defs=fdb
import flash.display.*;
import flash.events.*;
import flash.geom.*;
import flash.utils.*;
import flash.text.*;
import flash.net.*;

class Main extends Sprite {
  static var root0:Sprite;

  static function t(n:String, f:Void->Dynamic) {
    var r;
    try {
      r = Std.string(f());
    } catch (e:flash.errors.Error) {
      r = "ERR " + e.errorID;
    } catch (e:Dynamic) {
      r = "THROW " + e;
    }
    trace(n + " = " + (r.length > 200 ? r.substr(0, 60) + "..." + r.length : r));
  }

  static function rec(n:Int):Int {
    return rec(n + 1) + 1;
  }

  static function u(s:String):Dynamic
    return untyped __global__["flash.utils.getDefinitionByName"](s);

  static function main() {
    var r = root0 = new Sprite();
    flash.Lib.current.addChild(r);
    t("stack", function() return rec(0));
    t("stack again", function() {
      try {
        rec(0);
      } catch (e:Dynamic) {}
      return rec(0);
    });
    t("self child", function() return r.addChild(r));
    t("cycle", function() {
      var a = new Sprite(), b = new Sprite();
      a.addChild(b);
      return b.addChild(a);
    });
    t("null child", function() return r.addChild(null));
    t("childAt", function() return r.getChildAt(-1));
    t("setIndex", function() {
      var a = new Sprite();
      r.addChild(a);
      r.setChildIndex(a, 99);
      return 0;
    });
    t("remove while added", function() {
      var n = 0;
      var a = new Sprite();
      a.addEventListener("added", function(_) {
        n++;
        if (a.parent != null) a.parent.removeChild(a);
      });
      r.addChild(a);
      return n + " " + a.parent;
    });
    t("listener loop", function() {
      var n = 0;
      var d = new EventDispatcher();
      var f = null;
      f = function(_) {
        n++;
        d.addEventListener("x", function(_) n += 100);
        if (n < 200) d.dispatchEvent(new Event("x"));
      };
      d.addEventListener("x", f);
      d.dispatchEvent(new Event("x"));
      return n;
    });
    t("event twice", function() {
      var d = new EventDispatcher();
      var e = new Event("x");
      d.addEventListener("x", function(e:Event) {
        trace(e.target == d);
      });
      d.dispatchEvent(e);
      return d.dispatchEvent(e);
    });
    t("matrix nan", function() {
      r.transform.matrix = new Matrix(Math.NaN, Math.POSITIVE_INFINITY, 0, 0, Math.NaN, 1e30);
      return r.transform.matrix;
    });
    r.transform.matrix = new Matrix();
    t("size", function() {
      r.graphics.beginFill(1);
      r.graphics.drawRect(0, 0, 10, 10);
      r.width = 1e30;
      var s = r.width;
      r.width = Math.NaN;
      return s + " " + r.width + " " + r.scaleX;
    });
    r.transform.matrix = new Matrix();
    t("graphics", function() {
      var g = r.graphics;
      for (v in [Math.NaN, 1e30, -1e30, 1e-30, Math.POSITIVE_INFINITY]) {
        g.moveTo(v, v);
        g.lineTo(-v, 5);
        g.curveTo(v, v, 1, v);
        g.drawCircle(v, v, v);
        g.drawRoundRect(v, v, v, v, v, v);
        g.lineStyle(v, 1, v);
      }
      g.endFill();
      g.clear();
      return r.width;
    });
    t("path", function() {
      var g = r.graphics;
      g.beginFill(1);
      g.drawPath(flash.Vector.ofArray([1, 2, 3, 6, 99, -1]), flash.Vector.ofArray([1., 2.]));
      return r.getBounds(r);
    });
    t("triangles", function() {
      r.graphics.drawTriangles(flash.Vector.ofArray([0., 0., 5., 5., 9., 0.]),
        flash.Vector.ofArray([0, 1, 7]));
      return 0;
    });
    t("triangles odd", function() {
      r.graphics.drawTriangles(flash.Vector.ofArray([0., 0., 5.]));
      return 0;
    });
    t("gradient", function() {
      r.graphics.beginGradientFill(GradientType.LINEAR, [1, 2], [1], [0]);
      return 0;
    });
    t("bd 0", function() return new BitmapData(0, 5));
    t("bd rect", function() {
      var b = new BitmapData(4, 4);
      var v = b.getPixels(new Rectangle(-1e9, -1e9, 2e9, 2e9));
      return v.length;
    });
    t("bd setPixels short", function() {
      var b = new BitmapData(4, 4);
      var ba = new ByteArray();
      ba.writeInt(5);
      ba.position = 0;
      b.setPixels(b.rect, ba);
      return b.getPixel(0, 0);
    });
    t("bd setVector", function() {
      var b = new BitmapData(4, 4);
      b.setVector(b.rect, new flash.Vector(3));
      return 0;
    });
    t("bd disposed", function() {
      var b = new BitmapData(4, 4);
      b.dispose();
      return b.width;
    });
    t("bd draw self", function() {
      var b = new BitmapData(4, 4, true, 0x80ff0000);
      b.draw(b, new Matrix(1, 0, 0, 1, 1, 1));
      return b.getPixel32(2, 2);
    });
    t("bd disposed on stage", function() {
      var b = new BitmapData(4, 4);
      var m = new Bitmap(b);
      r.addChild(m);
      b.dispose();
      var c = new BitmapData(9, 9);
      c.draw(r);
      return m.width;
    });
    t("bd noise", function() {
      var b = new BitmapData(4, 4);
      b.perlinNoise(Math.NaN, 0, 99999, -1, true, true, 99);
      b.noise(-1, 300, -5);
      b.threshold(b, b.rect, new Point(), "??", 0);
      return 0;
    });
    t("bd palette", function() {
      var b = new BitmapData(4, 4);
      b.paletteMap(b, b.rect, new Point(), [1, 2], null, []);
      return b.getPixel(0, 0);
    });
    t("bd compare", function() return new BitmapData(4, 4).compare(new BitmapData(5, 4)));
    t("bd hit", function() return new BitmapData(4, 4).hitTest(new Point(), 0, "x"));
    t("ba read", function() return new ByteArray().readInt());
    t("ba utf", function() {
      var b = new ByteArray();
      b.writeShort(-1);
      b.position = 0;
      return b.readUTF();
    });
    t("ba pos", function() {
      var b = new ByteArray();
      b.position = -5;
      return b.position + " " + b.bytesAvailable;
    });
    t("ba utf8 bad", function() {
      var b = new ByteArray();
      for (v in [0xff, 0xc3, 0x41, 0xe4, 0xb8, 0, 0x42])
        b.writeByte(v);
      b.position = 0;
      var s = b.readUTFBytes(7);
      return [for (i in 0...s.length) s.charCodeAt(i)];
    });
    t("ba inflate", function() {
      var b = new ByteArray();
      b.writeUTFBytes("not zlib at all");
      b.uncompress();
      return 0;
    });
    t("ba lzma", function() {
      var b = new ByteArray();
      b.writeUTFBytes("not lzma at all, really not");
      b.uncompress(CompressionAlgorithm.LZMA);
      return 0;
    });
    t("ba object", function() {
      var b = new ByteArray();
      for (v in [0x0a, 0x7f, 0xff, 0xff, 0xff])
        b.writeByte(v);
      b.position = 0;
      return b.readObject();
    });
    t("ba cyc", function() {
      var a:Dynamic = {};
      a.a = a;
      var b = new ByteArray();
      b.writeObject(a);
      b.position = 0;
      var o:Dynamic = b.readObject();
      return o.a.a == o;
    });
    t("ba deep", function() {
      var a:Dynamic = {};
      var c = a;
      for (i in 0...3000) {
        c.n = {};
        c = c.n;
      }
      var b = new ByteArray();
      b.writeObject(a);
      b.position = 0;
      b.readObject();
      return b.length;
    });
    t("json", function() return untyped __global__["JSON"].parse("{\"a\":[1,2,{\"b\":null}]}").a.length);
    t("json bad", function() return untyped __global__["JSON"].parse("{a:1}"));
    t("json cyc", function() {
      var a:Dynamic = {};
      a.a = a;
      return untyped __global__["JSON"].stringify(a);
    });
    t("json deep", function() {
      var s = "";
      for (i in 0...3000)
        s += "[";
      return untyped __global__["JSON"].parse(s);
    });
    t("regex",
      function() return new flash.utils.RegExp("(a+)+$").exec("aaaaaaaaaaaaaaaaaaaaaaaaaaaab") == null);
    t("regex bad", function() return new flash.utils.RegExp("(").exec("a"));
    t("xml bad", function() return new flash.xml.XML("<a><b></a>"));
    t("xml deep", function() {
      var s = "", e = "";
      for (i in 0...300) {
        s += "<a>";
        e += "</a>";
      }
      return new flash.xml.XML(s + e).toXMLString().length;
    });
    t("xml self", function() {
      var x = new flash.xml.XML("<a><b/></a>");
      x.children()[0].appendChild(x);
      return x.toXMLString().length;
    });
    t("sort", function() {
      var a = [for (i in 0...500) i];
      a.sort(function(p, q) {
        a.push(1);
        return 1;
      });
      return a.length > 500;
    });
    t("sort throw", function() {
      var a = [3, 2, 1];
      a.sort(function(p, q) {
        throw "x";
      });
      return 0;
    });
    t("array len", function() {
      var a:Array<Int> = [];
      untyped a.length = 4294967295;
      a.push(1);
      return untyped a.length;
    });
    t("array idx", function() {
      var a:Array<Int> = [];
      a[2147483647] = 1;
      return a.length;
    });
    t("vector", function() {
      var v = new flash.Vector<Int>(3, true);
      v.push(1);
      return 0;
    });
    t("vector idx", function() {
      var v = new flash.Vector<Int>(3);
      return v[3];
    });
    t("text", function() {
      var f = new TextField();
      f.text = "abc";
      f.setSelection(-5, 99);
      f.replaceText(-1, 5, "x");
      return f.text;
    });
    t("text range", function() {
      var f = new TextField();
      f.text = "abc";
      return f.getTextFormat(5, 9);
    });
    t("text fmt", function() {
      var f = new TextField();
      f.text = "abc";
      f.setTextFormat(new TextFormat("nope", 1e9), 1, 99);
      return 0;
    });
    t("text html", function() {
      var f = new TextField();
      f.htmlText = "<b><i><p>&#99999999;&bogus;<a href='event:q'>x</b>";
      return f.text.length + " " + f.htmlText.length;
    });
    t("text null", function() {
      var f = new TextField();
      f.text = null;
      return 0;
    });
    t("text rect", function() {
      var f = new TextField();
      f.text = "a\n\nb";
      return f.getCharBoundaries(99) + " " + f.getLineText(9);
    });
    t("text big", function() {
      var f = new TextField();
      f.multiline = true;
      f.wordWrap = true;
      var s = "word ";
      for (i in 0...13)
        s += s;
      f.text = s;
      return f.length + " " + (f.numLines > 100) + " " + (f.maxScrollV > 10);
    });
    t("timer", function() return new Timer(-1));
    t("timer nan", function() return new Timer(Math.NaN));
    t("class", function() return u("no.Such"));
    t("dispatch null", function() return new EventDispatcher().dispatchEvent(null));
    t("proxy", function() {
      var o:Dynamic = {};
      o.toString = function() return o;
      return "" + o;
    });
    t("valueOf", function() {
      var o:Dynamic = {};
      o.valueOf = function() return 7;
      return o + 1;
    });
    t("mask self", function() {
      var s = new Sprite();
      s.graphics.beginFill(1);
      s.graphics.drawRect(0, 0, 5, 5);
      s.mask = s;
      r.addChild(s);
      var b = new BitmapData(5, 5);
      b.draw(r);
      return s.mask == s;
    });
    t("mask pair", function() {
      var a = new Sprite(), b = new Sprite();
      a.mask = b;
      b.mask = a;
      r.addChild(a);
      r.addChild(b);
      var c = new BitmapData(5, 5);
      c.draw(r);
      return (a.mask == b) + " " + (b.mask == a);
    });
    t("filter", function() {
      r.filters = [new flash.filters.BlurFilter(1e9, Math.NaN, -4)];
      var f:flash.filters.BlurFilter = cast r.filters[0];
      return f.blurX + " " + f.blurY + " " + f.quality;
    });
    t("filter null", function() {
      r.filters = [null];
      return r.filters.length;
    });
    t("filter wrong", function() {
      untyped r.filters = [5];
      return r.filters.length;
    });
    t("scale9", function() {
      r.scale9Grid = new Rectangle(5, 5, -1, 1e9);
      return r.scale9Grid;
    });
    t("scrollRect", function() {
      r.scrollRect = new Rectangle(Math.NaN, 1e30, -5, 0);
      return r.scrollRect;
    });
    t("blend", function() {
      r.blendMode = cast "nope";
      return r.blendMode;
    });
    t("loader", function() {
      var l = new Loader();
      return l.contentLoaderInfo.width;
    });
    t("loader add", function() return new Loader().addChild(new Sprite()));
    t("loadBytes null", function() {
      new Loader().loadBytes(null);
      return 0;
    });
    t("loadBytes empty", function() {
      new Loader().loadBytes(new ByteArray());
      return 0;
    });
    t("url null", function() {
      new URLLoader().load(null);
      return 0;
    });
    t("date", function() return untyped __new__(__global__["Date"], 1e20).getTime());
    t("parse",
      function() return untyped __global__["parseInt"]("zz", 99) + " " + __global__["parseFloat"]("1e999"));
    t("toString", function() return untyped (5.5).toString(1));
    t("toFixed", function() return untyped (1.5).toFixed(50));
    t("toPrecision", function() return untyped (1.5).toPrecision(0));
    t("decodeURI", function() return untyped __global__["decodeURI"]("%zz"));
    t("sound", function() {
      var s = new flash.media.Sound();
      return s.play(1e9, -5) == null;
    });
    t("sound length", function() return new flash.media.Sound().extract(new ByteArray(), 100));
    t("dict", function() {
      var d = new Dictionary(true);
      for (i in 0...20000)
        untyped d[{}] = i;
      return 1;
    });
    t("proto", function() {
      var f:Dynamic = untyped __global__["Object"].prototype;
      f.zork = 5;
      return untyped ({}).zork;
    });
    t("quality", function() {
      flash.Lib.current.stage.frameRate = 1e9;
      var a = flash.Lib.current.stage.frameRate;
      flash.Lib.current.stage.frameRate = -5;
      return a + " " + flash.Lib.current.stage.frameRate;
    });
    flash.Lib.current.stage.frameRate = 24;
    r.filters = [];
    r.scrollRect = null;
    r.scale9Grid = null;
    var n = 0;
    flash.Lib.current.addEventListener("enterFrame", function(_) {
      n++;
      if (n == 3) trace("alive");
      if (n == 5) throw "in frame";
      if (n == 8) trace("still alive " + r.numChildren);
    });
  }
}
