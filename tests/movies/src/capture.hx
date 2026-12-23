// movie: swf=11.8 size=550:400 fps=30 defs=network-sandbox
// Camera and Microphone (tests/player/capture.spec.ts): what they are, their status events, pictures and
// sound.
import flash.external.ExternalInterface as EI;
import flash.media.*;
import flash.events.*;
import flash.display.BitmapData;

class Main {
  static var cam:Camera;
  static var mic:Microphone;
  static var vid:Video;
  static var log = "";
  static var peak = 0.0;
  static var samples = 0;
  static var cross = 0;
  static var last = 0.0;
  static var acts = 0;

  static function say(s:String) {
    log += s + ";";
  }

  static function add(f:String, h:Dynamic)
    EI.addCallback(f, function(?a:Dynamic, ?b:Dynamic, ?c:Dynamic, ?d:Dynamic):Dynamic {
      try
        return h(a, b, c, d)
      catch (e:Dynamic)
        return "threw " + e;
    });

  static function sample(e:SampleDataEvent) {
    var d = e.data;
    while (d.bytesAvailable >= 4) {
      var v = d.readFloat();
      samples++;
      if (Math.abs(v) > peak) peak = Math.abs(v);
      if ((v < 0) != (last < 0)) cross++;
      last = v;
    }
  }

  static function main() {
    var st = flash.Lib.current.stage;
    st.scaleMode = flash.display.StageScaleMode.NO_SCALE;
    st.align = flash.display.StageAlign.TOP_LEFT;
    vid = new Video(320, 240);
    flash.Lib.current.addChild(vid);
    add("info",
      function(_, _, _,
          _) return Camera.isSupported
          + ","
          + Microphone.isSupported
          + ","
          + Camera.names.length
          + ","
          + Microphone.names.length);
    add("names", function(_, _, _, _) return Camera.names.join("|") + "/" + Microphone.names.join("|"));
    add("log", function(_, _, _, _) {
      var l = log;
      log = "";
      return l;
    });
    add("camera", function(w, h, fps, _) {
      cam = Camera.getCamera();
      if (cam == null) return "null";
      if (w != null) cam.setMode(w, h, fps);
      cam.addEventListener(StatusEvent.STATUS,
        function(e) say("cam " + e.code + " " + e.level + " " + cam.muted));
      cam.addEventListener(ActivityEvent.ACTIVITY, function(e) acts++);
      return cam.index
        + ","
        + cam.name
        + ","
        + cam.width
        + "x"
        + cam.height
        + "@"
        + cam.fps
        + ","
        + cam.muted;
    });
    add("attach", function(_, _, _, _) {
      vid.attachCamera(cam);
      return "ok";
    });
    add("detach", function(_, _, _, _) {
      vid.attachCamera(null);
      return "ok";
    });
    add("mode", function(w, h, fps, fav) {
      cam.setMode(w, h, fps, fav != false);
      return cam.width + "x" + cam.height + "@" + cam.fps;
    });
    add("cam",
      function(_, _, _,
          _) return cam.muted
          + ","
          + cam.currentFPS
          + ","
          + cam.activityLevel
          + ","
          + vid.videoWidth
          + "x"
          + vid.videoHeight);
    // the camera's own picture, and what the Video shows of it
    add("picture", function(x:Float, y:Float, how, _) {
      var b = new BitmapData(cam.width, cam.height, false, 0x123456);
      if (how == "draw") cam.drawToBitmapData(b);
      else
        b.draw(vid, new flash.geom.Matrix(cam.width / 320, 0, 0, cam.height / 240));
      return StringTools.hex(b.getPixel(Std.int(x * cam.width), Std.int(y * cam.height)), 6);
    });
    add("mic", function(rate, loop, _, _) {
      mic = Microphone.getMicrophone();
      if (mic == null) return "null";
      if (rate != null) mic.rate = rate;
      mic.setSilenceLevel(0);
      mic.addEventListener(StatusEvent.STATUS,
        function(e) say("mic " + e.code + " " + e.level + " " + mic.muted));
      if (loop == true) mic.setLoopBack(true);
      else
        mic.addEventListener(SampleDataEvent.SAMPLE_DATA, sample);
      return mic.index + "," + mic.name + "," + mic.rate + "," + mic.muted + "," + mic.gain;
    });
    add("micoff", function(_, _, _, _) {
      mic.removeEventListener(SampleDataEvent.SAMPLE_DATA, sample);
      mic.setLoopBack(false);
      return "ok";
    });
    add("heard", function(_, _, _, _) {
      var r = samples
        + ","
        + Math.round(peak * 100) / 100
        + ","
        + cross
        + ","
        + mic.activityLevel
        + ","
        + mic.muted;
      samples = 0;
      peak = 0;
      cross = 0;
      return r;
    });
    add("enhanced", function(_, _, _, _) {
      var m = Microphone.getEnhancedMicrophone();
      return m == null ? "null" : m.name
        + ","
        + (m.enhancedOptions == null ? "none" : Std.string(m.enhancedOptions.mode));
    });
    add("ready", function(_, _, _, _) return true);
  }
}
