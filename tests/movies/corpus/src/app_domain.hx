// movie: swf=11.8 size=320:240 fps=30
// A SWF loaded into new ApplicationDomain() is a sibling of the main movie's domain (children of the system
// domain): it defines its own Base (with m()) although the main movie has a Base too (creator5_b21:
// VerifyError #1053), and the main movie's classes are in ApplicationDomain.currentDomain
// (native/platform/system/sandbox.c, reflashed_root_domainenv). assets/adchild.swf is built from assets/adchild.hx
// (haxe -main Child -swf adchild.swf -swf-version 11 -dce no).
import flash.display.*;
import flash.events.*;
import flash.utils.ByteArray;
import flash.system.*;

@:file("assets/adchild.swf") class Child extends ByteArray {}

class Base {
  public function new() {}

  public var x = 1;
}

class Main {
  static function main() {
    T.start();
    T.guard(function() {
      new Base();
      var cur = ApplicationDomain.currentDomain;
      T.check(cur.hasDefinition("Main") && cur.hasDefinition("Base"), 1);
      var names:Dynamic = untyped cur.getQualifiedDefinitionNames(); // a Vector.<String>
      T.check(names.indexOf("Main") >= 0, 2);
      var l = new Loader();
      var ctx = new LoaderContext(false, new ApplicationDomain());
      ctx.allowCodeImport = true;
      l.contentLoaderInfo.addEventListener(Event.COMPLETE, function(_) {
        T.guard(function() {
          var d = ctx.applicationDomain;
          T.check(d.hasDefinition("Sub"), 3);
          var sub:Dynamic = Type.createInstance(d.getDefinition("Sub"), []);
          T.check(sub.m() == "sub", 4);
          T.check(d.getDefinition("Base") != Base && !d.hasDefinition("Main"), 5);
          T.pass();
        });
      });
      l.contentLoaderInfo.addEventListener(IOErrorEvent.IO_ERROR, function(_) T.fail(6));
      l.uncaughtErrorEvents.addEventListener(UncaughtErrorEvent.UNCAUGHT_ERROR, function(e) T.fail(7));
      l.loadBytes(new Child(), ctx);
    });
  }
}
