// movie: swf=11.8 size=320:240 fps=60
import flash.display3D.*;
import flash.utils.ByteArray;
import flash.utils.Endian;

class Main extends flash.display.Sprite {
  static function agal(vertex:Bool, ops:Array<Array<Int>>):ByteArray {
    var b = new ByteArray();
    b.endian = Endian.LITTLE_ENDIAN;
    b.writeByte(0xa0);
    b.writeUnsignedInt(1);
    b.writeByte(0xa1);
    b.writeByte(vertex ? 0 : 1);
    for (o in ops) { // [opcode, dstN, dstMask, dstType, srcN, srcType]
      b.writeUnsignedInt(o[0]);
      b.writeShort(o[1]);
      b.writeByte(o[2]);
      b.writeByte(o[3]);
      b.writeShort(o[4]);
      b.writeByte(0);
      b.writeByte(0xe4);
      b.writeByte(o[5]);
      b.writeByte(0);
      b.writeShort(0);
      b.writeUnsignedInt(0);
      b.writeUnsignedInt(0);
    }
    return b;
  }

  public function new() {
    super();
    var s3 = flash.Lib.current.stage.stage3Ds[0];
    s3.addEventListener(flash.events.Event.CONTEXT3D_CREATE, function(_) {
      var step = 'start';
      try {
        var c = s3.context3D;
        c.configureBackBuffer(320, 240, 0, false);
        step = 'buf';
        var vb = c.createVertexBuffer(3, 6);
        var v = new flash.Vector<Float>();
        for (x in [-0.8, -0.8, 0, 1, 0, 0, 0.8, -0.8, 0, 0, 1, 0, 0, 0.8, 0, 0, 0, 1])
          v.push(x);
        step = 'vbup';
        vb.uploadFromVector(v, 0, 3);
        step = 'ib';
        var ib = c.createIndexBuffer(3);
        var iv = new flash.Vector<UInt>();
        iv.push(0);
        iv.push(1);
        iv.push(2);
        step = 'ibup';
        ib.uploadFromVector(iv, 0, 3);
        step = 'prog';
        var p = c.createProgram();
        p.upload(agal(true, [[0, 0, 0xf, 3, 0, 0], [0, 0, 0xf, 4, 1, 0]]), // mov op,va0 ; mov v0,va1
          agal(false, [[0, 0, 0xf, 3, 0, 4]])); // mov oc,v0
        var n = 0;
        flash.Lib.current.addEventListener(flash.events.Event.ENTER_FRAME, function(_) {
          n++;
          c.clear((n % 60) / 120, 0, 0, 1);
          step = 'draw';
          c.setProgram(p);
          c.setVertexBufferAt(0, vb, 0, Context3DVertexBufferFormat.FLOAT_3);
          c.setVertexBufferAt(1, vb, 3, Context3DVertexBufferFormat.FLOAT_3);
          c.drawTriangles(ib);
          step = 'drawn';
          c.present();
          step = 'presented';
        });
      } catch (e:Dynamic) {
        new flash.net.URLLoader().load(new flash.net.URLRequest('http://localhost/ERR/'
          + step
          + '/'
          + StringTools.urlEncode(Std.string(e) + (e.errorID != null ? ' id=' + e.errorID : ''))));
      }
      new flash.net.URLLoader().load(new flash.net.URLRequest('http://localhost/DONE/' + step));
    });
    s3.requestContext3D();
  }

  static function main() {
    flash.Lib.current.addChild(new Main());
  }
}
