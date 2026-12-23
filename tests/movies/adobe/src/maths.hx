// movie: swf=11 size=400:400 fps=24 defs=fdb
class Main {
  static function main() {
    var v:Array<Array<Float>> = [
      [2, .5],
      [2, -.5],
      [.1, .5162],
      [10, -5],
      [10, 22],
      [3, 3],
      [1.1, 10],
      [2, 10],
      [7, .3333],
      [1.5, 2.5],
      [10, 2],
      [10, -1],
      [5, -2],
      [0.9, 60],
      [123.456, 1.7],
      [2.718281828, 3.14159],
      [1e5, .2],
      [9, .5],
      [27, 1 / 3]
    ];
    for (p in v) {
      var r = Math.pow(p[0], p[1]);
      var d = r - Math.floor(r * 1048576) / 1048576;
      trace(p[0] + "^" + p[1] + " = " + r + " rest " + d * 1e10);
    }
    var s:Array<Float> = [
      0,
      -0.0,
      1,
      -1,
      -2,
      2,
      .5,
      -.5,
      800,
      -800,
      1e300,
      Math.POSITIVE_INFINITY,
      Math.NEGATIVE_INFINITY,
      Math.NaN,
      -1.5
    ];
    for (a in s) {
      var o = "";
      for (b in s)
        o += " " + Math.pow(a, b) + "/" + Math.atan2(a, b) + (1 / Math.atan2(a, b) < 0 ? "-" : "");
      trace(a + ": " + o);
      trace(Math.exp(a) + " " + Math.log(a) + " " + Math.asin(a) + " " + Math.acos(a) + " " + Math.atan(a));
    }
    var f:Array<Float> = [.5, 1, 2, 3, 10, .1, .3, 12.8, 100.5, -.7];
    for (x in f)
      trace(x + " exp " + Math.exp(x) + " log " + Math.log(Math.abs(x)) + " atan " + Math.atan(x)
        + " atan2 " + Math.atan2(x, .7) + " asin " + Math.asin(x) + " acos " + Math.acos(x));
    var x = 0.0123;
    var acc = 0.0;
    for (i in 0...300) {
      x = (x * 1.37 + .7331) % 9;
      acc += Math.pow(x, 1.7)
        + Math.exp(x)
        + Math.atan2(x, 3.3)
        + Math.log(x)
        + Math.asin(x / 10)
        + Math.acos(x / 9);
      if (i % 10 == 0) trace(acc);
    }
  }
}
