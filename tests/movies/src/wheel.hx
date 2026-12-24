// movie: swf=11.8 size=320:240 fps=30
// The mouse wheel in ActionScript 3: traces each MOUSE_WHEEL's target and delta, and how far the text then is. A click
// turns the text field's mouseWheelEnabled off, or on again.
import flash.events.MouseEvent;
import flash.text.TextField;

class Main {
  static function main() {
    var stage = flash.Lib.current.stage;
    stage.scaleMode = flash.display.StageScaleMode.NO_SCALE;
    stage.align = flash.display.StageAlign.TOP_LEFT;

    var square = new flash.display.Sprite();
    square.name = "square";
    square.graphics.beginFill(0xff0000);
    square.graphics.drawRect(0, 0, 100, 100);
    stage.addChild(square);

    var field = new TextField();
    field.name = "field";
    field.x = 200;
    field.border = true;
    field.multiline = true;
    field.text = [for (i in 1...40) Std.string(i)].join("\n");
    stage.addChild(field);

    stage.addEventListener(MouseEvent.MOUSE_WHEEL, function(e:MouseEvent) {
      var target:flash.display.DisplayObject = cast e.target;
      flash.Lib.trace("wheel " + (target == stage ? "stage" : target.name) + " " + e.delta);
    });
    field.addEventListener(flash.events.Event.SCROLL, function(_) flash.Lib.trace("scroll " + field.scrollV));
    stage.addEventListener(MouseEvent.CLICK, function(_) {
      field.mouseWheelEnabled = !field.mouseWheelEnabled;
      flash.Lib.trace("enabled " + field.mouseWheelEnabled);
    });
    flash.Lib.trace("enabled " + field.mouseWheelEnabled);
    flash.Lib.trace("end");
  }
}
