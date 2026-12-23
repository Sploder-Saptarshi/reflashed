// movie: swf=11.8 size=320:240 fps=30
import flash.display.*;
import flash.events.*;
import flash.utils.ByteArray;
import flash.system.*;

@:file("assets/inner.swf") class Inner extends ByteArray {}

class Main {
  static function main() {
    T.start();
    T.guard(function() {
      var l = new Loader();
      var ctx = new LoaderContext(false, new ApplicationDomain());
      ctx.allowCodeImport = true;
      l.contentLoaderInfo.addEventListener(Event.COMPLETE, function(_) {
        T.guard(function() {
          var li = l.contentLoaderInfo;
          T.check(li.width == 320 && li.height == 240 && li.swfVersion >= 6, 1);
          // inner.swf is an AVM1 (AS2) movie: native gives AVM1Movie, actionScriptVersion 2
          T.check(Std.isOfType(l.content, AVM1Movie), 2);
          flash.Lib.current.addChild(l);
          T.check(untyped li.actionScriptVersion == 2, 3);
          l.unloadAndStop();
          T.pass();
        });
      });
      l.contentLoaderInfo.addEventListener(IOErrorEvent.IO_ERROR, function(_) T.fail(4));
      l.contentLoaderInfo.addEventListener(flash.events.AsyncErrorEvent.ASYNC_ERROR, function(_) T.fail(5));
      l.loadBytes(new Inner(), ctx);
    });
  }
}
