// movie: swf=11 size=400:400 fps=24 defs=fdb
class Main {
  static function main() {
    for (y in [1995, 2024, 2050, 1950])
      for (m in [0, 2, 5, 9, 11]) {
        var d = new Date(y, m, 31, 2, 30, 0);
        trace(d.toString()
          + " "
          + d.getTime()
          + " "
          + untyped d.getTimezoneOffset() + " " + untyped d.toLocaleString() + " " + untyped d.toUTCString());
      }
    trace(untyped __new__(__global__["Date"], 2000, 0, Math.POSITIVE_INFINITY).valueOf());
    trace(untyped __new__(__global__["Date"], 2024, 2, 10, 2, 30).toString()
      + " "
      + untyped __new__(__global__["Date"], 2024, 10, 3, 1, 30).toString());
  }
}
