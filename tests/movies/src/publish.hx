// movie: swf=25 size=400:300 fps=30
// Publishes the camera and microphone to <server>/test<codec>; FlashVars server: rtmp://<host>:<port>/live, codec:
// nelly, speex, h264, main (H.264 main profile).
import flash.media.*;
import flash.net.*;
import flash.events.*;

class Main {
  static function main() {
    var L = flash.external.ExternalInterface;
    function say(s:String) {
      L.call("console.log", "PUB " + s);
    }
    var cam = Camera.getCamera(), mic = Microphone.getMicrophone();
    cam.setMode(320, 240, 15);
    cam.setQuality(0, 85);
    mic.setSilenceLevel(0);
    var codec = flash.Lib.current.loaderInfo.parameters.codec;
    if (codec == "speex") {
      mic.codec = SoundCodec.SPEEX;
    } else if (codec == "pcma") mic.codec = SoundCodec.PCMA;
    else
      mic.rate = 22;
    var nc = new NetConnection();
    nc.client = {onBWDone: function() {}};
    nc.addEventListener(NetStatusEvent.NET_STATUS, function(e) {
      say(e.info.code);
      if (e.info.code != "NetConnection.Connect.Success") return;
      var ns = new NetStream(nc);
      ns.addEventListener(NetStatusEvent.NET_STATUS, function(e) say("ns " + e.info.code));
      if (codec == "h264" || codec == "main") {
        var h = new H264VideoStreamSettings();
        h.setProfileLevel(codec == "main" ? H264Profile.MAIN : H264Profile.BASELINE, H264Level.LEVEL_1);
        say("before " + ns.videoStreamSettings);
        ns.videoStreamSettings = h;
        say("same " + (ns.videoStreamSettings == h) + " " + h.codec + " " + h.profile + " " + h.level);
      }
      ns.attachCamera(cam);
      ns.attachAudio(mic);
      ns.publish("test" + codec, "live");
      var t = new flash.utils.Timer(2000);
      t.addEventListener("timer",
        function(_) say("fps "
          + cam.currentFPS
          + " act "
          + mic.activityLevel
          + " "
          + ns.info.toString().substr(0, 400)));
      t.start();
    });
    nc.connect(flash.Lib.current.loaderInfo.parameters.server);
  }
}
