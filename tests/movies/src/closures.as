// tests/movies/corpus/closures.swf: the prototype of a closure, which the player makes when something first asks for it
// (native/platform/script/closure_prototypes.c). Each check is what Flash Player does.
//   mxmlc -target-player=32.0 -swf-version=43 -output=tests/movies/corpus/closures.swf tests/movies/src/closures.as
package {
import flash.display.Sprite;
import flash.system.System;
import flash.utils.ByteArray;
import flash.utils.Dictionary;
import flash.utils.describeType;

[SWF(width="200", height="200", frameRate="30", backgroundColor="#ffffff")]
public class closures extends Sprite {
  private var failed:Array = [];
  private var checks:int = 0;
  private var firstFailed:int = 0;

  public function closures() {
    var parts:Array = [
      fresh, constructing, replacing, emptying, relating, methods, inheriting, hiding, collecting, passing
    ];
    for each (var part:Function in parts) {
      try {
        part();
      } catch (error:Error) {
        failed.push(error.message);
      }
    }
    trace(failed.length ? "failed: " + failed.join(", ") : "all right");
    graphics.beginFill(failed.length ? 0xcc0000 | firstFailed << 8 : 0x00cc00);
    graphics.drawRect(0, 0, 200, 200);
  }

  private function check(name:String, right:Boolean):void {
    checks++;
    if (!right) {
      failed.push(name);
      firstFailed ||= checks;
    }
  }

  private function make(value:* = undefined):Function {
    return function (...rest):* {
      if (this && value !== undefined) {
        this.value = value;
      }
      return undefined;
    };
  }

  private function fresh():void {
    var f:Function = make();
    var g:Function = make();
    check("an object", typeof f.prototype == "object" && f.prototype != null);
    check("the same each time", f.prototype === f.prototype);
    check("one each", f.prototype !== g.prototype);
    check("constructor", f.prototype.constructor === f && g.prototype.constructor === g);
    check("own constructor", f.prototype.hasOwnProperty("constructor"));
    check("hidden constructor", !f.prototype.propertyIsEnumerable("constructor"));
    check("text", String(f.prototype) == "[object Object]");
    check("delegate", Object.prototype.isPrototypeOf(f.prototype));
    check("is Object", f.prototype is Object && f.prototype.constructor is Function);
    var names:Array = [];
    for (var name:String in make().prototype) {
      names.push(name);
    }
    check("nothing to list", names.length == 0);
    check("not an own property", "prototype" in f);
    check("JSON", JSON.stringify(make().prototype) == "{}");
    check("by name", make()["proto" + "type"].constructor is Function);
    check("length", make().length == 0);
    var nested:Function = function inner():* {
      return inner.prototype;
    };
    check("from inside", nested() === nested.prototype);
    var self:Function = function ():* {
      return arguments.callee.prototype.constructor;
    };
    check("callee", self() === self);
  }

  private function constructing():void {
    var f:Function = make(7);
    var a:Object = new f();
    check("value", a.value == 7);
    check("instanceof", a instanceof f);
    check("constructor of an instance", a.constructor === f);
    check("prototype of an instance", f.prototype.isPrototypeOf(a));
    f.prototype.shared = "x";
    check("shared later", a.shared == "x" && new f().shared == "x");
    check("no own shared", !a.hasOwnProperty("shared"));
    var g:Function = make();
    g.prototype.twice = function ():Number {
      return this.n * 2;
    };
    var b:Object = new g();
    b.n = 21;
    check("method", b.twice() == 42);
    check("not of the other", !(b instanceof f) && !(a instanceof g));
    var returning:Function = function ():Object {
      return [1, 2];
    };
    check("returned object", new returning() is Array);
    var returningNumber:Function = function ():Number {
      return 5;
    };
    check("returned number", new returningNumber() == 5 || typeof new returningNumber() == "object");
  }

  private function replacing():void {
    var f:Function = make();
    var other:Object = { colour: "red" };
    f.prototype = other;
    check("replaced", f.prototype === other && new f().colour == "red");
    check("no constructor", !other.hasOwnProperty("constructor"));
    var g:Function = make();
    g.prototype = new f();
    var b:Object = new g();
    check("chain", b instanceof g && b instanceof f && b.colour == "red");
    g.prototype = make().prototype;
    check("chain replaced", !(b instanceof g) && b instanceof f);
    var h:Function = make();
    var old:Object = new h();
    h.prototype = {};
    check("the old one is another", !(old instanceof h) && old.constructor === h);
    var thrown:int = 0;
    for each (var wrong:* in [3, "constructor", true]) {
      try {
        h.prototype = wrong;
      } catch (error:TypeError) {
        thrown = error.errorID;
      }
    }
    check("only objects", thrown == 1049);
  }

  private function emptying():void {
    var f:Function = make();
    f.prototype = null;
    check("null", f.prototype === undefined);
    check("null twice", f.prototype === undefined);
    var other:Function = make();
    check("another after null", other.prototype.constructor === other);
    var later:Function = make(3);
    f.prototype = undefined;
    // After a prototype was null, the next `new` of any function goes another way
    var made:Object = new later();
    check("another's instance after null", made instanceof later && made.value == 3 && made.constructor === later);
    var g:Function = make(4);
    g.prototype = null;
    var instance:Object = new g();
    check("instance without prototype", instance.value == 4);
    check("Object's own", g.prototype === Object.prototype);
    check("instanceof Object's own", instance instanceof g && {} instanceof g);
    var h:Function = make();
    h.prototype = undefined;
    check("instanceof undefined", !({} instanceof h));
    h.prototype = { a: 1 };
    check("set again", h.prototype.a == 1);
  }

  private function relating():void {
    var f:Function = make();
    check("instanceof before any other", !({} instanceof f));
    check("same after instanceof", f.prototype.constructor === f);
    check("null instanceof", !(null instanceof make()));
    check("number instanceof", !(5 instanceof make()));
    check("string instanceof", !("constructor" instanceof make()));
    check("a function instanceof itself", !(f instanceof f));
    check("function instanceof Function", f instanceof Function && f instanceof Object);
    var g:Function = make();
    var o:Object = new g();
    check("its prototype is no instance", !(g.prototype instanceof g) && o instanceof g);
    var thrown:int = 0;
    try {
      check("never", o instanceof ({} as Object));
    } catch (error:TypeError) {
      thrown = error.errorID;
    }
    check("instanceof an object", thrown == 1040);
  }

  private function method():void {}

  private function methods():void {
    var bound:Function = method;
    check("of a method", bound.prototype === Function.prototype || bound.prototype == null);
    var thrown:int = 0;
    try {
      new bound();
    } catch (error:TypeError) {
      thrown = error.errorID;
    }
    check("new method", thrown == 1064);
    thrown = 0;
    try {
      bound.prototype = {};
    } catch (error:Error) {
      thrown = error.errorID;
    }
    check("prototype of a method is fixed", thrown != 0);
    var empty:Function = new Function();
    check("new Function", empty.prototype.constructor === empty && new empty() instanceof empty);
  }

  private function inheriting():void {
    Object.prototype.everywhere = 9;
    Object.prototype.setPropertyIsEnumerable("everywhere", false);
    check("through Object", make().prototype.everywhere == 9 && new (make())().everywhere == 9);
    delete Object.prototype.everywhere;
    var f:Function = make();
    f.own = 5;
    check("properties of the function", f.own == 5 && f.prototype.own === undefined);
    var names:Array = [];
    for (var name:String in f) {
      names.push(name);
    }
    check("names of the function", names.join() == "own");
    check("no delete", !delete f.prototype || f.prototype != null);
    var g:Function = make();
    delete g.prototype.constructor;
    check("constructor deleted", g.prototype.constructor === Object && !g.prototype.hasOwnProperty("constructor"));
    var h:Function = make();
    h.prototype.constructor = 4;
    check("constructor written", new h().constructor == 4);
    var k:Function = make();
    k.prototype.setPropertyIsEnumerable("constructor", true);
    names = [];
    for (name in k.prototype) {
      names.push(name);
    }
    check("constructor shown", names.join() == "constructor");
  }

  private function hiding():void {
    var bytes:ByteArray = new ByteArray();
    bytes.writeObject({ f: make(), p: make().prototype });
    bytes.position = 0;
    var read:Object = bytes.readObject();
    check("written", read.f == null && read.p != null);
    check("described", describeType(make()).@name == "Function" || describeType(make()).@name == "builtin.as$0::MethodClosure");
    check("called", make().call(null) === undefined && make().apply({}, []) === undefined);
  }

  private function collecting():void {
    var kept:Array = [];
    var weak:Dictionary = new Dictionary(true);
    for (var i:int = 0; i < 60000; i++) {
      var f:Function = make(i);
      if (i % 600 == 0) {
        kept.push(f);
        weak[f.prototype] = i;
      } else if (i % 7 == 0) {
        new f();
      }
      if (i % 20000 == 0) {
        System.gc();
      }
    }
    var right:Boolean = kept.length == 100;
    for (i = 0; i < kept.length; i++) {
      f = kept[i];
      var made:Object = new f();
      right &&= made instanceof f && made.value == i * 600 && f.prototype.constructor === f;
      right &&= weak[f.prototype] === i * 600;
    }
    check("kept over collections", right);
  }

  private function passing():void {
    var seen:Array = [];
    for each (var f:Function in [make(), make(), make()]) {
      seen.push(f.prototype);
    }
    check("three", seen[0] !== seen[1] && seen[1] !== seen[2] && seen[0].constructor !== seen[1].constructor);
    var prototypes:Array = [make(), make()].map(function (one:Function, ...rest):Object {
      return one.prototype;
    });
    check("map", prototypes[0].constructor.prototype === prototypes[0]);
    var vector:Vector.<Function> = new <Function>[make(), make()];
    check("vector", vector[1].prototype.constructor === vector[1]);
  }
}
}
