// movie: swf=11.8 size=320:240 fps=12
// movie: name=st3dgreater swf=11.8 size=320:240 fps=12 defs=greater
// greater: the depth is cleared to 0 and the farther square is drawn first. Flash's projector paints that green too.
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
    trace(step + ': ' + Std.string(e));
  }

  public function new() {
    super();
    var s3 = flash.Lib.current.stage.stage3Ds[0];
    s3.addEventListener(flash.events.Event.CONTEXT3D_CREATE, function(_) {
      var step = 'start';
      try {
        var c = s3.context3D;
        c.configureBackBuffer(320, 240, 0, true);
        step = 'vb';
        var vb = c.createVertexBuffer(8, 3);
        // A (green, near z=0.2) x[-0.8,0.2] y[-0.5,0.5]; B (red, far z=0.8) x[-0.2,0.8] y[-0.8,0.8]; B is
        // drawn AFTER A
        vb.uploadFromVector(vec([
          -0.8, 0.5, 0.2, 0.2, 0.5, 0.2, 0.2, -0.5, 0.2, -0.8, -0.5, 0.2, -0.2, 0.8, 0.8, 0.8, 0.8, 0.8,
          0.8, -0.8, 0.8, -0.2, -0.8, 0.8
        ]), 0, 8);
        var ibA = c.createIndexBuffer(6), ibB = c.createIndexBuffer(6);
        var ia = new flash.Vector<UInt>(), ic = new flash.Vector<UInt>();
        for (i in [0, 1, 2, 0, 2, 3]) {
          ia.push(i);
          ic.push(i + 4);
        }
        ibA.uploadFromVector(ia, 0, 6);
        ibB.uploadFromVector(ic, 0, 6);
        step = 'prog';
        var p = c.createProgram();
        p.upload(agal(true, [[0, 0, 0xf, 3, 0, 0, -1, 0, 0]]),
          agal(false, [[0, 0, 0xf, 3, 0, 1, -1, 0, 0]])); // mov op,va0 ; mov oc,fc0
        step = 'draw';
        #if greater
        c.clear(0, 0, 0, 1, 0, 0);
        c.setDepthTest(true, Context3DCompareMode.GREATER);
        #else
        c.clear(0, 0, 0, 1, 1.0, 0);
        c.setDepthTest(true, Context3DCompareMode.LESS);
        #end
        c.setProgram(p);
        c.setVertexBufferAt(0, vb, 0, Context3DVertexBufferFormat.FLOAT_3);
        c.setProgramConstantsFromVector(Context3DProgramType.FRAGMENT, 0, vec([0, 1, 0, 1]));
        c.drawTriangles(#if greater ibB #else ibA #end);
        c.setProgramConstantsFromVector(Context3DProgramType.FRAGMENT, 0, vec([1, 0, 0, 1]));
        c.drawTriangles(#if greater ibA #else ibB #end);
        step = 'drawn';
        c.present();
        step = 'presented';
      } catch (e:Dynamic) {
        err(step, e);
      }
    });
    s3.requestContext3D();
  }

  static function main() {
    flash.Lib.current.addChild(new Main());
  }
}
