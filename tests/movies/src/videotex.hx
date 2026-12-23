// movie: swf=32 size=320:240 fps=30
// A Stage3D VideoTexture playing a.flv (videoev.hx) next to the movie, drawn over the whole back buffer;
// paused after 1.5 s at the frame of 1.44 s. Events are traced and stored in the SharedObject "videotex".
import flash.display3D.*;
import flash.utils.ByteArray;
import flash.utils.Endian;

class Videotex extends flash.display.Sprite {
  // op: [opcode, dstN, dstMask, dstType, s1N, s1Type, s2N, s2Type, s2samplerBits]  (type: 0 attr, 1 const, 2
  // temp, 3 output, 4 varying, 5 sampler)
  static function src(b:ByteArray, n:Int, t:Int, sampler:Bool, bits:Int) {
    if (sampler) {
      b.writeShort(n);
      b.writeByte(0);
      b.writeByte(0);
      b.writeUnsignedInt(bits);
    } else {
      b.writeShort(n);
      b.writeByte(0);
      b.writeByte(t == 0 && n < 0 ? 0 : 0xe4);
      b.writeByte(t);
      b.writeByte(0);
      b.writeShort(0);
    }
  }

  static function agal(vertex:Bool, ops:Array<Array<Int>>):ByteArray {
    var b = new ByteArray();
    b.endian = Endian.LITTLE_ENDIAN;
    b.writeByte(0xa0);
    b.writeUnsignedInt(1);
    b.writeByte(0xa1);
    b.writeByte(vertex ? 0 : 1);
    for (o in ops) {
      b.writeUnsignedInt(o[0]);
      b.writeShort(o[1]);
      b.writeByte(o[2]);
      b.writeByte(o[3]);
      src(b, o[4], o[5], false, 0);
      if (o[7] == 5) src(b, o[6], 5, true, o[8]);
      else if (o[6] < 0) {
        b.writeUnsignedInt(0);
        b.writeUnsignedInt(0);
      } else
        src(b, o[6], o[7], false, 0);
    }
    return b;
  }

  static function vec(a:Array<Float>) {
    var v = new flash.Vector<Float>();
    for (x in a)
      v.push(x);
    return v;
  }

  var log:Array<String> = [];

  static var keep:Array<Dynamic> = [];

  function put(s:String) {
    log.push(s);
    untyped __global__["trace"]("V " + s);
    var so = flash.net.SharedObject.getLocal("videotex", "/");
    so.data.log = log.join("\n");
    so.flush();
  }

  public function new() {
    super();
    var s3 = flash.Lib.current.stage.stage3Ds[0];
    s3.addEventListener("error", function(e:Dynamic) put("error " + e.text));
    s3.addEventListener("context3DCreate", function(_) {
      try {
        var c = s3.context3D;
        put("driver " + c.driverInfo.split(" ")[0] + " video " + Context3D.supportsVideoTexture);
        c.configureBackBuffer(320, 240, 0, false);
        var t = c.createVideoTexture();
        var nc = new flash.net.NetConnection();
        nc.connect(null);
        var ns = new flash.net.NetStream(nc);
        ns.client = {};
        keep.push(ns);
        keep.push(t);
        var vb = c.createVertexBuffer(4, 5);
        vb.uploadFromVector(vec([-1, 1, 0, 0, 0, 1, 1, 0, 1, 0, 1, -1, 0, 1, 1, -1, -1, 0, 0, 1]), 0, 4);
        var ib = c.createIndexBuffer(6);
        var iv = new flash.Vector<UInt>();
        for (i in [0, 1, 2, 0, 2, 3])
          iv.push(i);
        ib.uploadFromVector(iv, 0, 6);
        var p = c.createProgram();
        p.upload(agal(true, [[0, 0, 0xf, 3, 0, 0, -1, 0, 0], [0, 0, 0xf, 4, 1, 0, -1, 0, 0]]),
          agal(false, [[0x28, 0, 0xf, 2, 0, 4, 0, 5, 5 | (1 << 28)], [0, 0, 0xf, 3, 0, 2, -1, 0, 0]]));
        var n = 0;
        function draw(_) {
          try {
            c.clear(0, 0, .5, 1);
            if (n > 0) {
              c.setProgram(p);
              c.setTextureAt(0, t);
              c.setVertexBufferAt(0, vb, 0, FLOAT_3);
              c.setVertexBufferAt(1, vb, 3, FLOAT_2);
              c.drawTriangles(ib);
            }
            c.present();
          } catch (e:Dynamic) {
            put("draw " + e);
            removeEventListener("enterFrame", draw);
          }
        }
        t.addEventListener("textureReady", function(_) {
          if (n++ == 0) put("ready " + t.videoWidth + "x" + t.videoHeight);
        });
        t.addEventListener("renderState", function(e:Dynamic) put("state " + e.status));
        ns.addEventListener("netStatus", function(e:Dynamic) put(e.info.code));
        t.attachNetStream(ns);
        ns.play("a.flv");
        haxe.Timer.delay(function() ns.pause(), 1500);
        haxe.Timer.delay(function() {
          ns.seek(1);
        }, 2000);
        addEventListener("enterFrame", draw);
      } catch (e:Dynamic)
        put("threw " + e);
    });
    s3.requestContext3D();
  }

  static function main() {
    flash.Lib.current.addChild(new Videotex());
  }
}
