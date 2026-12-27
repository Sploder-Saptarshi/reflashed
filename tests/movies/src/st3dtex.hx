// movie: swf=11.8 size=320:240 fps=12
import flash.display3D.*;
import flash.display3D.textures.Texture;
import flash.utils.ByteArray;
import flash.utils.Endian;

class Main extends flash.display.Sprite {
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

  static function err(step:String, e:Dynamic) {
    new flash.net.URLLoader().load(new flash.net.URLRequest('http://localhost/ERR/'
      + step
      + '/'
      + StringTools.urlEncode(Std.string(e) + (e.errorID != null ? ' id=' + e.errorID : ''))));
  }

  public function new() {
    super();
    var s3 = flash.Lib.current.stage.stage3Ds[0];
    s3.addEventListener(flash.events.Event.CONTEXT3D_CREATE, function(_) {
      var step = 'start';
      try {
        var c = s3.context3D;
        c.configureBackBuffer(320, 240, 0, false);
        step = 'bmp';
        var bd = new flash.display.BitmapData(64, 64, false,
          0xff0000); // quadrants: TL red, TR green, BL blue, BR yellow
        bd.fillRect(new flash.geom.Rectangle(32, 0, 32, 32), 0x00ff00);
        bd.fillRect(new flash.geom.Rectangle(0, 32, 32, 32), 0x0000ff);
        bd.fillRect(new flash.geom.Rectangle(32, 32, 32, 32), 0xffff00);
        step = 'tex';
        var t = c.createTexture(64, 64, Context3DTextureFormat.BGRA, false);
        t.uploadFromBitmapData(bd);
        step = 'vb';
        var vb = c.createVertexBuffer(4, 5);
        vb.uploadFromVector(vec([-0.8, 0.8, 0, 0, 0, 0.8, 0.8, 0, 1, 0, 0.8, -0.8, 0, 1, 1, -0.8, -0.8, 0, 0, 1]),
          0, 4);
        var ib = c.createIndexBuffer(6);
        var iv = new flash.Vector<UInt>();
        for (i in [0, 1, 2, 0, 2, 3])
          iv.push(i);
        ib.uploadFromVector(iv, 0, 6);
        step = 'prog';
        var p = c.createProgram();
        p.upload(agal(true,
          [[0, 0, 0xf, 3, 0, 0, -1, 0, 0], [0, 0, 0xf, 4, 1, 0, -1, 0, 0]]), // mov op,va0 ; mov v0,va1
          agal(false,
            // tex ft0,v0,fs0<2d,clamp,nomip,linear> ; mov oc,ft0
            [[0x28, 0, 0xf, 2, 0, 4, 0, 5, 5 | (1 << 28)], [0, 0, 0xf, 3, 0, 2, -1, 0, 0]]));
        step = 'draw';
        c.clear(0, 0, 0, 1);
        c.setProgram(p);
        c.setTextureAt(0, t);
        c.setVertexBufferAt(0, vb, 0, Context3DVertexBufferFormat.FLOAT_3);
        c.setVertexBufferAt(1, vb, 3, Context3DVertexBufferFormat.FLOAT_2);
        c.drawTriangles(ib);
        step = 'drawn';
        c.present();
        step = 'presented';
      } catch (e:Dynamic) {
        err(step, e);
      }
      new flash.net.URLLoader().load(new flash.net.URLRequest('http://localhost/DONE/' + step));
    });
    s3.requestContext3D();
  }

  static function main() {
    flash.Lib.current.addChild(new Main());
  }
}
