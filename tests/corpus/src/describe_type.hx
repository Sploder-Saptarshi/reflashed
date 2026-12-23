// movie: swf=11.8 size=320:240 fps=30
import flash.utils.*;
import flash.system.ApplicationDomain;

class Foo extends flash.display.Sprite {
  public var x1:Int = 3;
  public var name2:String;

  public function bar(a:Int):String {
    return "b";
  }

  public static var SC = 4;
}

class Main {
  static function main() {
    T.start();
    T.guard(function() {
      var dt:flash.xml.XML = untyped __global__["flash.utils.describeType"](new Foo());
      T.check(dt.attribute("name").toString().indexOf("Foo") >= 0, 1);
      T.check(dt.descendants("variable").length() >= 2 && dt.descendants("method").length() >= 1
        && dt.child("extendsClass").length() >= 2,
        2);
      var cls = Type.resolveClass("flash.display.Sprite");
      T.check(cls == flash.display.Sprite, 3);
      var ad = ApplicationDomain.currentDomain;
      T.check(ad.hasDefinition("flash.display.Shape") && ad.getDefinition("Foo") != null, 4);
      T.check(Type.getClassName(Type.getClass(new Foo())) == "Foo", 5);
      T.check(Type.getSuperClass(Foo) == flash.display.Sprite, 6);
      T.check(Type.getInstanceFields(Foo).indexOf("bar") >= 0, 7);
      var gq:Dynamic = untyped __global__["flash.utils.getQualifiedClassName"];
      T.check(gq(new Foo()) == "Foo" && gq(1) == "int" && gq("s") == "String", 8);
      var child = new ApplicationDomain(ad);
      T.d(child.parentDomain == null ? 1 : 2);
      T.d(child.parentDomain != null && child.parentDomain.hasDefinition("flash.display.Shape") ? 1 : 2);
      T.check(child.parentDomain != null, 9);
      T.check(Type.createInstance(Foo, []).x1 == 3, 10);
      T.check(Type.enumConstructor(Type.createEnumIndex(haxe.io.Error, 0)) == "Blocked", 11);
      T.pass();
    });
  }
}
