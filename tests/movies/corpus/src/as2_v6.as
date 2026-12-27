// SWF 6: setInterval, onEnterFrame, the drawing API, and methods of strings, arrays and Math
var ticks = 0;
_root.frames = 0;
_root.onEnterFrame = function () {
  _root.frames++;
};

_root.createEmptyMovieClip('drawing', 1);
_root.drawing.beginFill(0xff0000, 100);
_root.drawing.lineTo(10, 10);
_root.count = 1;

function tick() {
  ticks++;
  if (ticks > 4) {
    clearInterval(interval);
    check(_root.frames > 1, 1);
    check('abc'.toUpperCase() == 'ABC', 2);
    check([3, 1, 2].join('-') == '3-1-2', 3);
    check(Math.PI > 3 && Math.PI < 3.2, 4);
    check(parseInt('42') == 42, 5);
    check(String.fromCharCode(65) == 'A', 6);
    check(_root.count == 1, 7);
    check('a' + 'b' == 'ab', 8);
    check(2 + 3 == 5 && !(2 + 3 == 6), 9);
    pass();
  }
}

interval = setInterval(tick, 50);
