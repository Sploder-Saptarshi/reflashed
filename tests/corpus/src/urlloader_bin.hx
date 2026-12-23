// movie: swf=11.8 size=320:240 fps=30
import flash.net.*;
import flash.events.*;
import flash.utils.ByteArray;

class Main {
  static function main() {
    T.start();
    T.guard(function() {
      var l = new URLLoader();
      l.dataFormat = URLLoaderDataFormat.BINARY;
      var prog = 0;
      l.addEventListener(ProgressEvent.PROGRESS, function(_) prog++);
      l.addEventListener(Event.COMPLETE, function(_) {
        T.guard(function() {
          var b:ByteArray = l.data;
          T.check(b.length == 15 && b.readUTFBytes(15) == "hello-from-host", 1);
          var l2 = new URLLoader();
          l2.addEventListener(Event.COMPLETE, function(_) {
            T.guard(function() {
              T.check(l2.data == "hello-from-host", 2);
              post();
            });
          });
          l2.addEventListener(IOErrorEvent.IO_ERROR, function(_) T.fail(3));
          l2.load(new URLRequest("data.txt?q=1"));
        });
      });
      l.addEventListener(IOErrorEvent.IO_ERROR, function(_) T.fail(4));
      l.addEventListener(SecurityErrorEvent.SECURITY_ERROR, function(_) T.fail(5));
      l.load(new URLRequest("data.txt"));
    });
  }

  static function post() {
    var r = new URLRequest("data.txt");
    r.method = URLRequestMethod.POST;
    var v = new URLVariables();
    v.a = "1";
    r.data = v;
    var l = new URLLoader();
    l.addEventListener(Event.COMPLETE, function(_) T.pass());
    l.addEventListener(IOErrorEvent.IO_ERROR,
      function(_) T.pass()); /* host may 404/501 POST: either way no trap */ l.load(r);
  }
}
