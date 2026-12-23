// movie: swf=11.8 size=400:300 fps=30 colour=ffff00 defs=native-trace
import flash.display3D.*;
import flash.display3D.textures.*;
import flash.display.*;
import flash.events.*;
import flash.geom.*;
import flash.Vector;

// Four Stage3Ds one over the other, a Shape above them; each clears to its colour and draws a triangle.
// mode=... in the query:
// 1 changes positions after 40 frames, 2 disposes of number 2, 3 hides number 1, 4 leaves entry 0 without a
// context, 5 asks for
// 1 to 3 after 20 frames, 6 makes the Stage3Ds the whole stage's size, 7 uses entry 0 only.
class Main {
  static function op(b:flash.utils.ByteArray, o:Int, dt:Int, dn:Int, dm:Int, s:Array<Int>) {
    b.writeUnsignedInt(o);
    b.writeShort(dn);
    b.writeByte(dm);
    b.writeByte(dt);
    for (i in 0...2) {
      if (i * 3 < s.length) {
        b.writeShort(s[i * 3]);
        b.writeByte(0);
        b.writeByte(s[i * 3 + 1]);
        b.writeByte(s[i * 3 + 2]);
        b.writeByte(0);
        b.writeShort(0);
      } else {
        b.writeUnsignedInt(0);
        b.writeUnsignedInt(0);
      }
    }
  }

  static function prog(frag:Bool) {
    var b = new flash.utils.ByteArray();
    b.endian = flash.utils.Endian.LITTLE_ENDIAN;
    b.writeByte(0xa0);
    b.writeUnsignedInt(1);
    b.writeByte(0xa1);
    b.writeByte(frag ? 1 : 0);
    if (frag) op(b, 0, 3, 0, 15, [0, 0xe4, 1]);
    else
      op(b, 0, 3, 0, 15, [0, 0xe4, 0]);
    return b;
  }

  static function main() {
    var s = flash.Lib.current.stage, n = 0, late = [];
    s.scaleMode = StageScaleMode.NO_SCALE;
    s.align = StageAlign.TOP_LEFT;
    var mode = Std.parseInt(flash.Lib.current.loaderInfo.parameters.mode);
    if (mode == null) mode = 0;
    var g = new Shape();
    g.graphics.beginFill(0x00ff00, 0.5);
    g.graphics.drawCircle(200, 150, 40);
    flash.Lib.current.addChild(g);
    var col = [0xff0000, 0x0000ff, 0x808080, 0xff00ff],
      ctx:Array<Context3D> = [],
      draw:Array<Void->Void> = [];
    for (i in 0...4) {
      if (mode == 4 && i == 0 || mode == 7 && i > 0) continue;
      var t = s.stage3Ds[i];
      if (mode != 6) {
        t.x = 20 + i * 60;
        t.y = 20 + i * 40;
      }
      t.addEventListener(Event.CONTEXT3D_CREATE, function(_) {
        var c = t.context3D;
        ctx[i] = c;
        mode == 6 ? c.configureBackBuffer(400, 300 - i * 60, 0,
          true) : c.configureBackBuffer(160, 120, 0, true);
        var p = c.createProgram();
        p.upload(prog(false), prog(true));
        c.setProgram(p);
        var v = c.createVertexBuffer(3, 2);
        v.uploadFromVector(Vector.ofArray([-0.8, -0.8, 0.8, -0.8, 0.0, 0.8]), 0, 3);
        c.setVertexBufferAt(0, v, 0, Context3DVertexBufferFormat.FLOAT_2);
        c.setProgramConstantsFromVector(Context3DProgramType.FRAGMENT, 0,
          Vector.ofArray([1.0, 1 - i / 3, i / 3, 1.0]), 1);
        var ib = c.createIndexBuffer(3);
        ib.uploadFromVector(Vector.ofArray([(0 : UInt), 1, 2]), 0, 3);
        draw[i] = function() {
          var k = col[i];
          c.clear((k >> 16) / 255, (k >> 8 & 255) / 255, (k & 255) / 255, 1);
          c.drawTriangles(ib);
          c.present();
        };
      });
      t.addEventListener(ErrorEvent.ERROR, function(e) trace("error " + i + " " + e));
      if (mode == 5 && i > 0) late.push(t) else
        t.requestContext3D();
    }
    s.addEventListener(Event.ENTER_FRAME, function(_) {
      n++;
      for (i in 0...4)
        if (draw[i] != null) draw[i]();
      if (n == 40) {
        if (mode == 1) for (i in 0...4) {
          s.stage3Ds[i].x = 200 - i * 50;
          s.stage3Ds[i].y = 10 + i * 45;
        }
        if (mode == 2) {
          draw[2] = null;
          ctx[2].dispose();
        }
        if (mode == 3) s.stage3Ds[1].visible = false;
      }
      if (n == 20) for (t in late)
        t.requestContext3D();
      if (n == 60) trace("ready");
    });
  }
}
