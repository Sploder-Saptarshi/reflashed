// movie: swf=11 size=320:240 fps=30
// The addresses a movie sees when its server redirects /go/<file> to /movies/<file>, reported as one line. Flash Player
// 32's projector gives those after the redirect, and `redirected`.
import flash.display.Loader;
import flash.events.*;
import flash.net.*;

class Main extends flash.display.Sprite {
  static function path(url:String) {
    return ~/^\w+:\/\/[^\/]+/.replace(url, "");
  }

  static function main() {
    var own = flash.Lib.current.loaderInfo.url;
    var loader = new Loader();
    var info = loader.contentLoaderInfo;
    var redirected = null;
    info.addEventListener(HTTPStatusEvent.HTTP_STATUS, function(e) {
      // the property is for SWF 37 and later; the text has it for all
      var flag = ~/redirected=\w+/;
      redirected = flag.match(e.toString()) ? flag.matched(0) : "no flag";
    });
    info.addEventListener(Event.COMPLETE, function(_) {
      var text = path(own) + " " + path(info.url) + " " + redirected;
      new URLLoader().load(new URLRequest("/report?m=" + StringTools.urlEncode(text)));
    });
    loader.load(new URLRequest("/go/pageapi.swf")); // one without a class Main, which would be this one
  }
}
