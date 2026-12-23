Stage.scaleMode="noScale"; Stage.align="TL";
createEmptyMovieClip("a", 1); a.beginFill(0xff0000); a.moveTo(0,0); a.lineTo(100,0); a.lineTo(100,100); a.lineTo(0,100); a.endFill();
a.createEmptyMovieClip("b", 1); a.b.beginFill(0xff); a.b.moveTo(20,20); a.b.lineTo(60,20); a.b.lineTo(60,60); a.b.lineTo(20,60); a.b.endFill();
createTextField("t", 5, 200, 0, 100, 100); t.border = true; t.multiline = true; t.text = "1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n13";
var l = {}; l.onMouseWheel = function(d, c) { trace("wheel " + d + " " + c + " " + typeof(c) + " n=" + arguments.length + " scroll " + t.scroll); }; Mouse.addListener(l);
trace("ready");
