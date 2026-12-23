// movie: swf=11.8 size=320:240 fps=30
import flash.utils.*;
import flash.net.ObjectEncoding;

class Item {
  public var a:Int;
  public var s:String;

  public function new() {}
}

class Main {
  static function main() {
    T.start();
    T.guard(function() {
      var d = new ByteArray();
      for (i in 0...2000)
        d.writeByte((i * 7 + (i >> 5)) & 0x3f);
      var orig = d.length;
      var z = new ByteArray();
      z.writeBytes(d);
      z.compress();
      T.check(z.length < orig / 2, 1);
      z.uncompress();
      T.check(z.length == orig && z[1234] == d[1234], 2);
      var f = new ByteArray();
      f.writeBytes(d);
      f.deflate();
      T.check(f.length < orig / 2, 3);
      f.inflate();
      T.check(f.length == orig && f[19999] == d[19999], 4);
      var l = new ByteArray();
      l.writeBytes(d);
      l.compress(CompressionAlgorithm.LZMA);
      T.check(l.length < orig / 2 && l.length > 20, 5);
      l.uncompress(CompressionAlgorithm.LZMA);
      T.check(l.length == orig && l[777] == d[777], 6);
      var zz = new ByteArray();
      zz.writeBytes(d);
      zz.compress(CompressionAlgorithm.DEFLATE);
      zz.uncompress(CompressionAlgorithm.DEFLATE);
      T.check(zz.length == orig, 7);
      var a = new ByteArray();
      a.objectEncoding = ObjectEncoding.AMF3;
      untyped __global__["flash.net.registerClassAlias"]("Item", Item);
      var it = new Item();
      it.a = 5;
      it.s = "ß";
      a.writeObject({
        n: 1.5,
        arr: ([1, "x", null, true] : Array<Dynamic>),
        date: new Date(2020, 1, 2, 0, 0, 0),
        it: it,
        ba: d,
        v: new flash.Vector<Int>()
      });
      a.position = 0;
      var o:Dynamic = a.readObject();
      T.check(o.n == 1.5
        && o.arr[1] == "x"
        && o.date.getFullYear() == 2020
        && o.it.s == "ß"
        && o.ba.length == orig,
        8);
      var e = new ByteArray();
      e.endian = Endian.LITTLE_ENDIAN;
      e.writeInt(0x01020304);
      e.writeDouble(3.25);
      e.writeUTF("héllo");
      e.writeFloat(1.5);
      e.writeShort(-2);
      e.position = 0;
      T.check(e[0] == 4 && e.readInt() == 0x01020304 && e.readDouble() == 3.25 && e.readUTF() == "héllo"
        && e.readFloat() == 1.5 && e.readShort() == -2,
        9);
      var h = new ByteArray();
      h.writeUTFBytes("Hello");
      h.position = 0;
      T.check(h.toString() == "Hello" && h.bytesAvailable == 5, 10);
      h.clear();
      T.check(h.length == 0, 11);
      T.d(11);
      var sh = new ByteArray();
      sh.writeByte(7);
      var shOk = false;
      try {
        sh.shareable = true;
        shOk = sh.shareable;
      } catch (e:Dynamic) {
        shOk = true;
      } /* native: ArgumentError #3806 outside a Worker */ T.check(shOk && sh.length == 1, 12);
      T.pass();
    });
  }
}
