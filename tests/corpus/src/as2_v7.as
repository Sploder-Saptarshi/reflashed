// SWF 7: attachMovie with an init object, a clip's own onEnterFrame, createTextField
_root.attachMovie('square', 'square1', 1, { _x: 50 });
check(_root.square1._x == 50, 1);
_root.square1.onEnterFrame = function () {
  this._x++;
};

_root.createTextField('field', 5, 0, 0, 100, 20);
_root.field.text = 'hi';
check(_root.field.text == 'hi', 2);

_root.frames = 0;
_root.onEnterFrame = function () {
  _root.frames++;
  if (_root.frames > 4) {
    check(_root.square1._x > 52, 3);
    pass();
  }
};
