// movie: swf=11.8 size=320:240 fps=30
import flash.utils.*;

class P extends Proxy {
  public var log = "";

  var store = new Map<String, Dynamic>();

  override function getProperty(name:Dynamic):Dynamic {
    log += "g";
    return store.get(Std.string(name));
  }

  override function setProperty(name:Dynamic, v:Dynamic):Void {
    log += "s";
    store.set(Std.string(name), v);
  }

  override function callProperty(name:Dynamic, rest:haxe.extern.Rest<Dynamic>):Dynamic {
    log += "c";
    return rest.length;
  }

  override function hasProperty(name:Dynamic):Bool {
    return store.exists(Std.string(name));
  }
}

class Main {
  static function st(d:Dynamic, k:Dynamic, v:Dynamic) {
    untyped d[k] = v;
  }

  static function ld(d:Dynamic, k:Dynamic):Dynamic {
    return untyped d[k];
  }

  static function main() {
    T.start();
    T.guard(function() {
      var v = new flash.Vector<Int>();
      for (i in 0...10)
        v.push(9 - i);
      v.sort(function(a, b) return a - b);
      T.check(v[0] == 0 && v.length == 10, 1);
      var v2 = v.slice(2, 5);
      T.check(v2.length == 3 && v2[0] == 2, 2);
      v.splice(1, 2);
      T.check(v.length == 8, 3);
      var fl = new flash.Vector<Float>(3, true);
      T.check(fl.fixed && fl.length == 3, 4);
      var sv = new flash.Vector<String>();
      sv.push("b");
      sv.push("a");
      sv.sort(function(a, b) return a < b ? -1 : 1);
      T.check(sv.join(",") == "a,b", 5);
      var dct:Dynamic = new Dictionary(false);
      var k1 = {};
      var k2 = {};
      st(dct, k1, 1);
      st(dct, k2, 2);
      T.check(ld(dct, k1) == 1 && ld(dct, k2) == 2, 6);
      T.check(untyped __keys__(dct).length == 2, 7);
      var wd:Dynamic = new Dictionary(true);
      st(wd, k2, 1);
      untyped __delete__(dct, k1);
      T.check(ld(dct, k1) == null, 8);
      var p = new P();
      var pd:Dynamic = p;
      pd.foo = 5;
      T.check(pd.foo == 5 && p.log == "sg", 9);
      T.check(pd.bar(1, 2, 3) == 3, 10);
      T.pass();
    });
  }
}
