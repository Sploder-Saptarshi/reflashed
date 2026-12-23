// movie: swf=11.8 size=320:240 fps=30
class Main {
  static function main() {
    T.start();
    T.guard(function() {
      var r = ~/(\d+)-(\w+)/gi;
      T.check(r.match("ab 12-xy zz 3-q") && r.matched(1) == "12" && r.matched(2) == "xy", 1);
      T.check(r.replace("1-a 22-bb", "[$2:$1]") == "[a:1] [bb:22]", 2);
      T.d(~/\s*,\s*/g.split("a , b,c ,d").length);
      T.check(~/\s*,\s*/g.split("a , b,c ,d").length == 4, 3);
      T.check(~/^(?=.*\d)(?=.*[a-z]).{4,}$/.match("ab12"), 4);
      T.check(~/(a)\1/.match("xaay"), 5);
      T.check(~/\bfoo\b/i.match("a FOO b"), 6);
      var s = "héllo wörld ünï";
      var r7 = ~/[\u00e0-\u00ff]+/;
      T.check(r7.match(s) && r7.matched(0).length == 1, 7);
      T.check(~/(?:x|y)+?z/s.match("xyxyz"), 8);
      var cnt = 0;
      var re = ~/o/g;
      var str = "foo boo";
      var p = 0;
      while (re.matchSub(str, p)) {
        cnt++;
        p = re.matchedPos().pos + 1;
      }
      T.check(cnt == 4, 9);
      var big = new StringBuf();
      for (i in 0...2000)
        big.add("word" + i + " ");
      T.check(~/word1999/.match(big.toString()), 10);
      var nr:Dynamic = untyped __new__(untyped __global__["RegExp"], "(?P<y>\\d{4})-(?P<m>\\d\\d)", "x");
      var e = nr.exec("on 2024-05-06");
      T.check(e != null && e.y == "2024" && e.m == "05", 11);
      T.pass();
    });
  }
}
