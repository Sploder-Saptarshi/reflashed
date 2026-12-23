// tests/movies/drag2.swf: drag.hx in ActionScript 2. Traces the mouse's events of a listener and of a clip, and where the
// square is that the clip's onPress starts to drag.
Stage.scaleMode = 'noScale';
Stage.align = 'TL';

function rectangle(name, depth, colour, width, height) {
  var clip = _root.createEmptyMovieClip(name, depth);
  clip.beginFill(colour, 100);
  clip.moveTo(0, 0);
  clip.lineTo(width, 0);
  clip.lineTo(width, height);
  clip.lineTo(0, height);
  clip.endFill();
  return clip;
}

var area = rectangle('area', 1, 0xdddddd, 260, 240);
var square = rectangle('square', 2, 0x3366cc, 40, 40);
square._x = 100;
square._y = 100;

area.onPress = function () {
  trace('onPress');
  square.startDrag();
};
area.onRelease = function () {
  trace('onRelease');
  square.stopDrag();
};
area.onReleaseOutside = function () {
  trace('onReleaseOutside');
};
area.onDragOut = function () {
  trace('onDragOut');
};
area.onDragOver = function () {
  trace('onDragOver');
};
area.onRollOver = function () {
  trace('onRollOver');
};
area.onRollOut = function () {
  trace('onRollOut');
};

var listener = new Object();
listener.onMouseMove = function () {
  trace('onMouseMove ' + _root._xmouse + ',' + _root._ymouse);
};
listener.onMouseDown = function () {
  trace('onMouseDown');
};
listener.onMouseUp = function () {
  trace('onMouseUp ' + _root._xmouse + ',' + _root._ymouse);
};
Mouse.addListener(listener);

var lastX = square._x;
_root.onEnterFrame = function () {
  if (square._x != lastX) {
    lastX = square._x;
    trace('square ' + square._x + ',' + square._y);
  }
};

trace('ready');
stop();
