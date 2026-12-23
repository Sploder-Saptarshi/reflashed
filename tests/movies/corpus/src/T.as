// The corpus' harness in ActionScript 2 (T.hx is the same for ActionScript 3): the stage becomes green when a movie
// passes, and red when a check fails, with the check's number as the amount of green.
function finish(colour) {
  if (!_root.done) {
    _root.done = true;
    var cover = _root.createEmptyMovieClip('cover', 9999);
    cover.beginFill(colour, 100);
    cover.moveTo(0, 0);
    cover.lineTo(320, 0);
    cover.lineTo(320, 240);
    cover.lineTo(0, 240);
    cover.lineTo(0, 0);
    cover.endFill();
  }
}

function pass() {
  finish(0x00cc00);
}

function check(holds, number) {
  if (!holds) {
    finish(0xcc0000 + number * 256);
  }
}

