// movie: swf=11 size=100:100 fps=24 defs=fdb
import flash.Vector;
import flash.display.BitmapData;
import flash.display.Shader;
import flash.display.ShaderJob;
import flash.errors.Error;
import flash.utils.ByteArray;
import flash.utils.Endian;

/** Assembles Pixel Bender bytecode: a kernel whose output is the float4 register `out`. */
class Kernel {
  /** Integer registers have numbers of their own. */
  public static inline var INT = 0x8000;

  public static inline var XYZW = 0x1b;

  static inline var OUT = 0;

  public var code = new ByteArray();

  public function new(outputType = 4) {
    code.endian = Endian.LITTLE_ENDIAN;
    code.writeByte(0xa5);
    code.writeInt(1);
    code.writeByte(0xa4);
    code.writeShort(4);
    code.writeUTFBytes("test");
    parameter(1, 2, 20, 0xc, "_OutCoord");
    parameter(2, outputType, OUT, 0xf0 >> outputType & 0xf, "dst");
  }

  public function parameter(qualifier:Int, type:Int, register:Int, mask:Int, name:String) {
    code.writeByte(0xa1);
    code.writeByte(qualifier);
    code.writeByte(type);
    code.writeShort(register);
    code.writeByte(mask);
    text(name);
  }

  public function text(s:String) {
    code.writeUTFBytes(s);
    code.writeByte(0);
  }

  public function op(opcode:Int, to:Int, mask:Int, from:Int, swizzle = XYZW, matrix = 0, size = 0) {
    if (size == 0) {
      size = matrix > 0 ? 1 : (mask & 1) + (mask >> 1 & 1) + (mask >> 2 & 1) + (mask >> 3 & 1);
    }
    code.writeByte(opcode);
    code.writeShort(to);
    code.writeByte(mask << 4 | matrix << 2 | size - 1);
    source(from, swizzle);
  }

  public function source(from:Int, swizzle = XYZW, size = 1) {
    code.writeShort(from);
    code.writeByte(swizzle);
    code.writeByte(size - 1 << 6);
  }

  public function floats(register:Int, values:Array<Float>) {
    for (i in 0...values.length) {
      code.writeByte(0x32);
      code.writeShort(register);
      code.writeByte(0x80 >> i);
      code.endian = Endian.BIG_ENDIAN;
      code.writeFloat(values[i]);
      code.endian = Endian.LITTLE_ENDIAN;
    }
  }

  public function ints(register:Int, values:Array<Int>) {
    for (i in 0...values.length) {
      code.writeByte(0x32);
      code.writeShort(INT | register);
      code.writeByte(0x80 >> i);
      code.writeShort(values[i]);
      code.writeShort(0);
    }
  }

  /** The output, from a register with integers. */
  public function outputInts(register:Int, ?mask = 0xf) {
    op(0x1f, OUT, mask, INT | register);
  }

  public function shader():Shader {
    code.position = 0;
    return new Shader(code);
  }
}

class Main {
  static function main() {
    arithmetic();
    vectors();
    matrices();
    comparisons();
    integers();
    selection();
    branches();
    sampling();
    properties();
    outputs();
    refusals();
    trace("done");
  }

  static function show(values:Vector<Float>):String {
    var rounded = [];
    for (v in values) {
      // Adobe's arithmetic is not the same on every processor in the last places
      var number = Math.isFinite(v) ? Math.round(v * 100) / 100 : v;
      // the bits of an integer, as a float
      rounded.push(v != 0 && Math.abs(v) < 1e-30 ? "tiny" : Std.string(number));
    }
    return rounded.join(" ");
  }

  static function run(name:String, build:Kernel->Void, width = 1, height = 1, ?input:BitmapData) {
    var result = "";
    try {
      var kernel = new Kernel();
      build(kernel);
      var shader = kernel.shader();
      if (input != null) {
        Reflect.field(shader.data, "src").input = input;
      }
      var output = new Vector<Float>();
      new ShaderJob(shader, output, width, height).start(true);
      result = show(output);
    } catch (e:Error) {
      result = "error " + e.errorID;
    }
    trace(name + ": " + result);
  }

  static function hex(n:Int):String {
    return StringTools.hex(n, 2).toLowerCase();
  }

  static function arithmetic() {
    for (opcode in [
      0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19,
      0x1a, 0x1b, 0x1c, 0x1d
    ]) {
      run("float " + hex(opcode), function(k) {
        k.floats(0, [3, -2.5, .25, 7]);
        k.floats(1, [2, .75, .5, 1.3]);
        k.op(opcode, 0, 0xf, 1);
      });
      run("swizzled " + hex(opcode), function(k) {
        k.floats(0, [3, 2.5, .25, 7]);
        k.floats(1, [2, .75, .5, 1.3]);
        k.op(opcode, 0, 0x5, 1, 0xd2);
      });
    }
  }

  static function vectors() {
    for (opcode in [0x23, 0x24, 0x25, 0x26]) {
      for (mask in [0xc, 0xe, 0xf]) {
        run("vector " + hex(opcode) + " " + hex(mask), function(k) {
          k.floats(0, [1, 2, 3, 4]);
          k.floats(1, [2, -3, 6, 5]);
          k.op(opcode, 0, opcode == 0x24 ? 0x4 : mask, 1, Kernel.XYZW, 0, mask == 0xc ? 2 : mask == 0xe ? 3 : 4);
        });
      }
    }
    run("cross", function(k) {
      k.floats(0, [1, 2, 3, 4]);
      k.floats(1, [2, -3, 6, 5]);
      k.op(0x27, 0, 0xe, 1);
    });
  }

  static function matrices() {
    for (matrix in 1...4) {
      var columns = matrix == 1 ? 1 : matrix + 1;
      var setUp = function(k:Kernel) {
        for (c in 0...columns) {
          k.floats(4 + c, [1 + c, 2 - c, 3 * c + .5, c - 4]);
          k.floats(8 + c, [2 - c, .5 + c, 1.5, 3 * c - 2]);
        }
      };
      for (opcode in [0x01, 0x02, 0x03, 0x04, 0x1d, 0x20]) {
        for (c in 0...columns) {
          run("matrix" + (matrix + 1) + " " + hex(opcode) + " column " + c, function(k) {
            setUp(k);
            k.op(opcode, 4, 0, 8, Kernel.XYZW, matrix);
            k.op(0x1d, 0, 0xf, 4 + c);
          });
        }
      }
      for (opcode in [0x21, 0x22]) {
        run("matrix" + (matrix + 1) + " " + hex(opcode), function(k) {
          setUp(k);
          k.floats(0, [1, -2, 3, .5]);
          k.op(opcode, 0, 0xf0 >> matrix + 1 & 0xf, 8, Kernel.XYZW, matrix);
        });
      }
      for (other in [4, 8]) {
        for (opcode in [0x28, 0x29]) {
          run("matrix" + (matrix + 1) + " " + hex(opcode) + " " + other, function(k) {
            setUp(k);
            k.op(opcode, 4, 0, other, Kernel.XYZW, matrix);
            k.outputInts(0, 0x8);
          });
        }
      }
    }
  }

  static function comparisons() {
    for (opcode in [0x28, 0x29, 0x2a, 0x2b, 0x3b, 0x3c]) {
      var mask = opcode < 0x2a ? 0x8 : 0xf;
      run("compare " + hex(opcode), function(k) {
        k.floats(1, [1, 2, 3, 4]);
        k.floats(2, [1, 3, 2, 4]);
        k.op(opcode, 1, 0xf, 2);
        k.outputInts(0, mask);
      });
      run("compare ints " + hex(opcode), function(k) {
        k.ints(1, [1, 2, 3, 4]);
        k.ints(2, [1, 3, 2, 4]);
        k.op(opcode, Kernel.INT | 1, 0xf, Kernel.INT | 2);
        k.outputInts(0, mask);
      });
    }
  }

  static function integers() {
    // from integers, through another integer register
    for (opcode in [0x01, 0x02, 0x03, 0x05, 0x1d]) {
      run("int " + hex(opcode), function(k) {
        k.ints(1, [9, 4, 7, 2]);
        k.ints(2, [2, 4, 3, 5]);
        k.op(opcode, Kernel.INT | 1, 0xf, Kernel.INT | 2);
        k.op(0x1f, 0, 0xf, Kernel.INT | 1);
      });
    }
    run("float to int", function(k) {
      k.floats(1, [1.9, -1.9, 100.5, 0]);
      k.op(0x1e, Kernel.INT | 1, 0xf, 1);
      k.op(0x1f, 0, 0xf, Kernel.INT | 1);
    });
    for (opcode in [0x37, 0x39]) {
      run("to bool " + hex(opcode), function(k) {
        k.floats(1, [1.9, -1.9, 0, .5]);
        k.ints(1, [3, 0, 1, 0]);
        k.op(opcode, Kernel.INT | 2, 0xf, opcode == 0x37 ? 1 : Kernel.INT | 1);
        k.outputInts(2);
      });
    }
    for (opcode in [0x38, 0x3a]) {
      run("to float " + hex(opcode), function(k) {
        k.ints(1, [3, 0, 1, 0]);
        k.op(opcode, 0, 0xf, Kernel.INT | 1);
      });
    }
    for (opcode in [0x2c, 0x2d, 0x2e, 0x2f]) {
      run("logic " + hex(opcode), function(k) {
        k.ints(1, [0, 1, 0, 1]);
        k.ints(2, [0, 0, 1, 1]);
        for (i in 0...4) {
          k.op(opcode, Kernel.INT | 1, 8 >> i, Kernel.INT | 2, i << 6);
        }
        k.outputInts(1);
      });
    }
    for (opcode in [0x3d, 0x3e]) {
      for (value in [0, 1]) {
        run((opcode == 0x3d ? "any " : "all ") + value, function(k) {
          k.ints(1, [1, value, 1, 1]);
          k.ints(2, [0, value, 0, 0]);
          k.ints(3, [0, 0, 0, 0]);
          k.op(opcode, Kernel.INT | 3, 0xf, Kernel.INT | (opcode == 0x3d ? 2 : 1));
          k.outputInts(3);
        });
      }
    }
  }

  static function selection() {
    for (value in [0, 1]) {
      run("select one " + value, function(k) {
        k.ints(1, [value, 1 - value, 0, 0]);
        k.floats(1, [1, 2, 3, 4]);
        k.floats(2, [5, 6, 7, 8]);
        k.op(0x33, 0, 0xf, Kernel.INT | 1, Kernel.XYZW, 0, 1);
        k.source(1, Kernel.XYZW, 4);
        k.source(2, 0xe4, 4);
      });
      run("select single " + value, function(k) {
        k.ints(1, [value, 1 - value, 0, 0]);
        k.floats(1, [1, 2, 3, 4]);
        k.floats(2, [5, 6, 7, 8]);
        k.op(0x33, 0, 0x4, Kernel.INT | 1, 0x40, 0, 1);
        k.source(1, 0xc0);
        k.source(2, 0x80);
      });
    }
  }

  static function branches() {
    for (first in [0, 1]) {
      for (second in [0, 1]) {
        run("if " + first + " " + second, function(k) {
          k.ints(1, [first, second, 0, 0]);
          k.floats(1, [1, 2, 3, 4]);
          k.floats(0, [10, 10, 10, 10]);
          k.op(0x34, 0, 0, Kernel.INT | 1, 0x00, 0, 1);
          k.op(0x01, 0, 0x8, 1);
          k.op(0x34, 0, 0, Kernel.INT | 1, 0x40, 0, 1);
          k.op(0x01, 0, 0x4, 1);
          k.op(0x35, 0, 0, 0, 0, 0, 1);
          k.op(0x01, 0, 0x2, 1);
          k.op(0x36, 0, 0, 0, 0, 0, 1);
          k.op(0x35, 0, 0, 0, 0, 0, 1);
          k.op(0x01, 0, 0x1, 1);
          k.op(0x36, 0, 0, 0, 0, 0, 1);
        });
      }
    }
  }

  static function picture():BitmapData {
    var bitmap = new BitmapData(3, 2, true, 0);
    var colours = [0xffff0000, 0xff00ff00, 0xff0000ff, 0x80ffffff, 0xff000000, 0xff336699];
    for (i in 0...6) {
      bitmap.setPixel32(i % 3, Std.int(i / 3), colours[i]);
    }
    return bitmap;
  }

  static function texture(k:Kernel, channels = 4) {
    k.code.writeByte(0xa3);
    k.code.writeByte(0);
    k.code.writeByte(channels);
    k.text("src");
  }

  static function sample(k:Kernel, opcode:Int, coordinates:Int) {
    k.code.writeByte(opcode);
    k.code.writeShort(0);
    k.code.writeByte(0xf1);
    k.code.writeShort(coordinates);
    k.code.writeByte(Kernel.XYZW);
    k.code.writeByte(0);
  }

  static function sampling() {
    run("coordinates", function(k) {
      k.op(0x1d, 0, 0xc, 20);
    }, 2, 2);
    for (opcode in [0x30, 0x31]) {
      run("sample " + hex(opcode), function(k) {
        texture(k);
        sample(k, opcode, 20);
      }, 3, 2, picture());
      run("sample between " + hex(opcode), function(k) {
        texture(k);
        k.floats(5, [.25, .75, 0, 0]);
        k.op(0x01, 20, 0xc, 5);
        sample(k, opcode, 20);
      }, 3, 2, picture());
    }
    run("no input", function(k) {
      texture(k);
      sample(k, 0x30, 20);
    });
  }

  static function metadata(k:Kernel, opcode:Int, type:Int, key:String) {
    k.code.writeByte(opcode);
    k.code.writeByte(type);
    k.text(key);
  }

  static function properties() {
    var kernel = new Kernel();
    metadata(kernel, 0xa0, 12, "vendor");
    kernel.text("someone");
    metadata(kernel, 0xa0, 8, "version");
    kernel.code.writeShort(7);
    texture(kernel, 3);
    var names = ["float", "float2", "float3", "float4", "matrix2x2", "matrix3x3", "matrix4x4", "int", "int2", "int3", "int4"];
    var counts = [1, 2, 3, 4, 4, 9, 16, 1, 2, 3, 4];
    for (i in 0...names.length) {
      var type = i + 1, isInt = type >= 8, isMatrix = type > 4 && type < 8;
      kernel.parameter(1, type, (isInt ? Kernel.INT : 0) | 30 + 4 * i, isMatrix ? 0 : 0xf0 >> counts[i] & 0xf, "p_" + names[i]);
      for (key in ["minValue", "defaultValue"]) {
        metadata(kernel, 0xa2, type, key);
        for (n in 0...counts[i]) {
          if (isInt) {
            kernel.code.writeShort(n + key.length);
          } else {
            kernel.code.endian = Endian.BIG_ENDIAN;
            kernel.code.writeFloat(n + key.length + .5);
            kernel.code.endian = Endian.LITTLE_ENDIAN;
          }
        }
      }
      metadata(kernel, 0xa2, 12, "description");
      kernel.text("the " + names[i]);
    }
    kernel.op(0x1d, 0, 0xf, 30 + 4 * 3);
    kernel.op(0x01, 0, 0xf, 30 + 4 * 5 + 1);

    var shader = kernel.shader(), data = shader.data;
    trace("data: " + data.name + " " + data.vendor + " " + data.version);
    var input = Reflect.field(data, "src");
    trace("input: " + input.name + " " + input.index + " " + input.channels + " " + input.input + " " + input.width + "x" + input.height);
    for (name in names) {
      var p = Reflect.field(data, "p_" + name);
      trace("parameter: " + [p.name, p.type, p.index, p.value, p.minValue, p.defaultValue, p.description].join(" "));
    }

    Reflect.field(data, "src").input = picture();
    Reflect.field(data, "p_float4").value = [1, 2, 3, 4];
    var output = new Vector<Float>();
    new ShaderJob(shader, output, 1, 1).start(true);
    trace("with parameters: " + show(output));
  }

  static function outputs() {
    for (type in 1...5) {
      var kernel = new Kernel(type);
      kernel.floats(0, [1, 2, 3, 4]);
      var output = new Vector<Float>();
      try {
        new ShaderJob(kernel.shader(), output, 2, 1).start(true);
        trace("output " + type + ": " + show(output));
      } catch (e:Error) {
        trace("output " + type + ": error " + e.errorID);
      }
    }
  }

  static function refusals() {
    var i1 = Kernel.INT | 1;
    run("unknown opcode", function(k) k.op(0x40, 0, 0xf, 1));
    run("size", function(k) k.op(0x01, 0, 0xf, 1, Kernel.XYZW, 0, 2));
    run("int and float", function(k) k.op(0x01, 0, 0xf, i1));
    run("int matrix", function(k) k.op(0x01, i1, 0, 1, Kernel.XYZW, 1));
    run("matrix sine", function(k) k.op(0x0c, 1, 0, 1, Kernel.XYZW, 1));
    run("matrix and mask", function(k) k.op(0x01, 1, 0xf, 1, Kernel.XYZW, 1));
    run("cross of two", function(k) k.op(0x27, 1, 0xc, 1));
    run("normalize one", function(k) k.op(0x23, 1, 0x8, 1));
    run("float logic", function(k) k.op(0x2d, 1, 0x8, 1));
    run("if float", function(k) k.op(0x34, 0, 0, 1, 0, 0, 1));
    run("if without end", function(k) k.op(0x34, 0, 0, i1, 0, 0, 1));
    run("else without if", function(k) k.op(0x35, 0, 0, 0, 0, 0, 1));
    run("end without if", function(k) k.op(0x36, 0, 0, 0, 0, 0, 1));
    run("cut off", function(k) k.code.writeByte(0x01));
    run("version 2", function(k) {
      k.code.writeByte(0xa5);
      k.code.writeInt(2);
    });
    run("bytes", function(k) {
      k.code.clear();
      k.code.writeInt(0);
    });
  }
}
