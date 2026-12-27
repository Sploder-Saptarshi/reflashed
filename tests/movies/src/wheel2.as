// tests/movies/wheel2.swf: the mouse wheel in ActionScript 2. Traces what a Mouse listener is told, and the text's
// scroll.
Stage.scaleMode = 'noScale';
Stage.align = 'TL';

function square(parent, name, colour, left, size) {
  var clip = parent.createEmptyMovieClip(name, 1);
  clip.beginFill(colour, 100);
  clip.moveTo(left, left);
  clip.lineTo(left + size, left);
  clip.lineTo(left + size, left + size);
  clip.lineTo(left, left + size);
  clip.endFill();
  return clip;
}

square(square(_root, 'outer', 0xff0000, 0, 100), 'inner', 0x0000ff, 20, 40);

_root.createTextField('field', 5, 200, 0, 100, 100);
field.border = true;
field.multiline = true;
field.text = '1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n13';

var listener = {};
listener.onMouseWheel = function (delta, clip) {
  trace('wheel ' + delta + ' ' + clip + ' scroll ' + field.scroll);
};
Mouse.addListener(listener);

listener.onMouseDown = function () {
  field.mouseWheelEnabled = !field.mouseWheelEnabled;
  trace('enabled ' + field.mouseWheelEnabled);
};
trace('enabled ' + field.mouseWheelEnabled);
trace('end');
