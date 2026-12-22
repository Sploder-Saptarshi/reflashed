var so = SharedObject.getLocal("a1n", "/"); var L = "";
function put(s) { trace(s); L += s + "\n"; so.data.log = L; so.flush(); }
var nc = new NetConnection(); nc.onStatus = function(i) { put("nc " + i.code); }; put("connect " + nc.connect(null) + " " + nc.isConnected + " " + nc.uri);
var ns; var files = ["b.flv", "c.mp4", "a.flv", "missing.flv"]; var n = 0; var id;
function next() {
  clearInterval(id); if (n == files.length) { put("end"); return; }
  var f = files[n++]; ns = new NetStream(nc); ns.setBufferTime(0.5); put(f + " buffer " + ns.bufferTime);
  ns.onStatus = function(i) { put("  " + i.code + " " + i.level + " t=" + Math.round(this.time) + " " + the_video.width + "x" + the_video.height); };
  ns.onMetaData = function(i) { put("  meta " + i.duration + " " + i.width + " " + i.height + " " + i.videocodecid + " " + i.audiocodecid); };
  ns.onPlayStatus = function(i) { put("  ps " + i.code); };
  the_video.attachVideo(ns); ns.play(f); id = setInterval(mid, 1500);
}
function mid() { clearInterval(id); put("  mid " + (ns.time > .8) + " " + ns.bytesLoaded + "/" + ns.bytesTotal + " vc=" + ns.videocodec + " ac=" + ns.audiocodec + " " + ns.liveDelay + " fps=" + (ns.currentFps > 0) + " dec=" + ns.decodedFrames);
  ns.pause(); put("  paused"); ns.seek(2); id = setInterval(res, 800); }
function res() { clearInterval(id); put("  resumed t=" + ns.time); ns.pause(); id = setInterval(fin, 2500); }
function fin() { clearInterval(id); put("  fin " + Math.round(ns.time)); ns.close(); the_video.clear(); next(); }
next();
