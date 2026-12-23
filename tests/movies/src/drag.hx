// movie: swf=11.8 size=320:240 fps=30
// A drag that leaves the stage (tests/player/drag.spec.ts): a button under everything starts and stops the
// drag of a square, as in sploder.net's creators; trace() has every mouse event with its target, and the
// square's place when it has moved.
import flash.display.*;
import flash.events.*;

class Main extends Sprite {
  public function new() {
    super();
    var st = flash.Lib.current.stage;
    st.scaleMode = StageScaleMode.NO_SCALE;
    st.align = StageAlign.TOP_LEFT;
    var box = function(c, x, y, w, h) {
      var s = new Shape();
      s.graphics.beginFill(c);
      s.graphics.drawRect(x, y, w, h);
      return s;
    };
    var f = box(0xdddddd, 0, 0, 260, 240), b = new SimpleButton(f, f, f, f);
    b.name = 'button';
    addChild(b);
    var c = new Sprite();
    c.name = 'square';
    c.mouseEnabled = c.mouseChildren = false;
    c.addChild(box(0x3366cc, 0, 0, 40, 40));
    c.x = 100;
    c.y = 100;
    addChild(c);
    b.addEventListener(MouseEvent.MOUSE_DOWN, function(_) c.startDrag());
    b.addEventListener(MouseEvent.MOUSE_UP, function(_) c.stopDrag());
    var name = function(o:Dynamic) return o == st ? 'stage' : o == b ? 'button' : o == null ? 'null' : 'root';
    var all = [
      MouseEvent.MOUSE_MOVE,
      MouseEvent.MOUSE_DOWN,
      MouseEvent.MOUSE_UP,
      MouseEvent.CLICK,
      MouseEvent.MOUSE_OVER,
      MouseEvent.MOUSE_OUT,
      'releaseOutside'
    ];
    for (t in all)
      st.addEventListener(t,
        function(e:MouseEvent) say(t
          + ' '
          + name(e.target)
          + ' '
          + e.stageX
          + ','
          + e.stageY
          + ' '
          + (e.buttonDown ? 'down' : 'up')));
    st.addEventListener(Event.MOUSE_LEAVE, function(_) say('mouseLeave'));
    var lx = c.x, ly = c.y;
    st.addEventListener(Event.ENTER_FRAME, function(_) if (c.x != lx || c.y != ly) {
      lx = c.x;
      ly = c.y;
      say('square ' + lx + ',' + ly);
    });
    say('ready');
  }

  static function say(s:String)
    flash.Lib.trace(s);

  static function main()
    flash.Lib.current.addChild(new Main());
}
