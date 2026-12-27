// movie: swf=10 size=100:50 fps=20
// For tests/extension/pages.ts: says hello to the server in its FlashVars, and tells scripts what came of it.
import flash.events.*;
import flash.external.ExternalInterface;
import flash.net.XMLSocket;

class XmlSocketMovie {
  static function main() {
    var log:Array<String> = [], socket = new XMLSocket();
    ExternalInterface.addCallback("log", function() return log.join(", "));
    socket.addEventListener(Event.CONNECT, function(_) {
      log.push("open");
      socket.send("<hello/>");
    });
    socket.addEventListener(DataEvent.DATA, function(e:DataEvent) log.push(e.data));
    socket.addEventListener(SecurityErrorEvent.SECURITY_ERROR, function(_) log.push("refused"));
    socket.addEventListener(IOErrorEvent.IO_ERROR, function(_) log.push("error"));
    var parameters = flash.Lib.current.loaderInfo.parameters;
    socket.connect(parameters.host, Std.parseInt(parameters.port));
  }
}
