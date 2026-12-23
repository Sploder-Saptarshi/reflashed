var so = SharedObject.getLocal("a1", "/"); var L = "";
function put(s) { trace(s); L += s + "\n"; so.data.log = L; so.flush(); }
var nc = new NetConnection(); nc.connect(null); var ns = new NetStream(nc);
put("def " + the_video.smoothing + " " + the_video.deblocking + " " + the_video.width + "x" + the_video.height + " " + ns.bufferTime + " " + ns.time + " " + ns.currentFps + " " + ns.bufferLength + " " + ns.bytesTotal);
the_video.smoothing = true; the_video._x = 3.4; the_video._y = 5.7; the_video._width = 283.3; the_video._height = 211.7;
put("set " + the_video.smoothing + " " + the_video._width + " " + the_video._height + " " + the_video._xscale);
ns.onStatus = function(i) { put(i.code + " " + i.level + " " + the_video.width + "x" + the_video.height); if (i.code == "NetStream.Play.Start") { ns.pause(true); ns.seek(1); } };
ns.onMetaData = function(i) { put("meta " + i.duration + " " + i.width + " " + i.height); };
the_video.attachVideo(ns); ns.play("a.flv");
