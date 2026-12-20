// JIT test: int and Number arithmetic edge cases
class Main {
  public static function run():String {
    var out = [];
    var a:Int = 0x7fffffff; a += 1; out.push("wrap " + a);
    var b:Int = -7; out.push("div " + (b / 2) + " mod " + (b % 3) + " idiv " + Std.int(b / 2));
    out.push("shift " + (1 << 31) + " " + (-16 >> 2) + " " + (-16 >>> 28) + " " + (1 << 33));
    var u:UInt = 0xffffffff; var uf:Float = u; out.push("uint " + uf + " " + (uf + 1));
    var z = 0.0; out.push("nan " + (z / z) + " inf " + (1 / z) + " ninf " + (-1 / z));
    out.push("int(nan) " + Std.int(z / z) + " int(1e10) " + Std.int(1e10) + " int(-2.7) " + Std.int(-2.7));
    var s = 0.0; for (i in 1...1001) s += 1.0 / i; out.push("harm " + Math.round(s * 1e6));
    out.push("math " + Math.floor(-2.5) + " " + Math.ceil(2.1) + " " + Math.abs(-3) + " " + Math.max(2, 9) + " " + Math.sqrt(144));
    var x = 12345; var h = 0; for (i in 0...100) { h = (h * 31 + x + i) | 0; } out.push("hash " + h);
    var f:Float = 0.1 + 0.2; out.push("fp " + (f == 0.3 ? "T" : "F") + " " + f);
    out.push("cmp " + (3 < 3.5 ? "T" : "F") + (-1 < 0 ? "T" : "F") + ("a" < "b" ? "T" : "F"));
    return out.join(" | ");
  }
  static function main() {}
}
