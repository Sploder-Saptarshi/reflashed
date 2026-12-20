// JIT test: strings and arrays
class Main {
  public static function run():String {
    var out = [];
    var s = ""; for (i in 0...50) s += String.fromCharCode(65 + i % 26); out.push(s.substr(20, 10) + " " + s.length);
    out.push("idx " + s.indexOf("XYZ") + " " + s.lastIndexOf("AB") + " " + s.charCodeAt(3) + " " + s.toLowerCase().substring(0, 5));
    var parts = "a,b,,c".split(","); out.push("split " + parts.length + " " + parts.join("|"));
    var arr = [5, 3, 9, 1, 7]; arr.sort(function(x, y) return x - y); out.push("sort " + arr.join(","));
    arr.reverse(); arr.push(0); arr.unshift(10); out.push("arr " + arr.join(",") + " pop " + arr.pop() + " shift " + arr.shift());
    var sl = arr.slice(1, 3); var sp = arr.splice(1, 2); out.push("slice " + sl.join(",") + " splice " + sp.join(",") + " rest " + arr.join(","));
    var m = [for (i in 0...10) i * i].filter(function(v) return v % 2 == 0).map(function(v) return v + 1); out.push("fm " + m.join(","));
    var big = []; for (i in 0...10000) big.push(i); var t = 0; for (v in big) t += v; out.push("big " + t);
    return out.join(" | ");
  }
  static function main() {}
}
