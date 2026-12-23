// movie: swf=11 size=200:100 fps=12
// Text that no key types: an input method's, a dead key's, characters outside the BMP
// (tests/player/keyboard.spec.ts). Each text and what the field then holds; a click on the right half takes
// the focus away from the field.
import flash.events.*;
import flash.text.*;

class Main {
  static function main() {
    var root = flash.Lib.current, st = root.stage, t = new TextField();
    t.type = TextFieldType.INPUT;
    t.border = true;
    t.width = 90;
    t.height = 80;
    t.x = t.y = 5;
    t.defaultTextFormat = new TextFormat("_sans", 14);
    function tr(s:String)
      untyped __global__["trace"](s);
    root.addChild(t);
    t.addEventListener("textInput", function(e:TextEvent) tr("input " + e.text));
    t.addEventListener("change", function(e) tr("is " + t.text));
    t.addEventListener("focusIn", function(e) tr("focusIn"));
    t.addEventListener("focusOut", function(e) tr("focusOut"));
    st.addEventListener("keyDown", function(e:KeyboardEvent) tr("down " + e.keyCode + " " + e.charCode));
    st.addEventListener("deactivate", function(e) tr("deactivate"));
    st.addEventListener("mouseDown", function(e) if (st.mouseX > 100) st.focus = null);
    tr("end");
  }
}
