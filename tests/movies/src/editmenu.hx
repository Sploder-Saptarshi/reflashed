// movie: swf=11.8 size=320:240 fps=30
// The Edit menu of text fields: an input field, a selectable dynamic one, a password one, one that is not
// selectable, and a field under a movie-made ContextMenu; the focus and selection are traced on each change
import flash.text.TextField;
import flash.text.TextFieldType;
import flash.text.TextFormat;

class EditMenu {
  static function main() {
    var s = flash.Lib.current.stage, last = "", all:Array<TextField> = [];
    s.scaleMode = flash.display.StageScaleMode.NO_SCALE;
    s.align = flash.display.StageAlign.TOP_LEFT;
    for (i in 0...5) {
      var t = new TextField();
      t.defaultTextFormat = new TextFormat("_sans", 16);
      t.x = 10;
      t.y = 10 + i * 40;
      t.width = 200;
      t.height = 26;
      t.border = true;
      t.text = ["input text", "selectable text", "secret", "fixed text", "own menu"][i];
      t.name = "f" + i;
      if (i == 0 || i == 2 || i == 4) t.type = TextFieldType.INPUT;
      if (i == 2) t.displayAsPassword = true;
      if (i == 3) t.selectable = false;
      if (i == 4) {
        var m = new flash.ui.ContextMenu();
        m.customItems.push(new flash.ui.ContextMenuItem("Mine"));
        t.contextMenu = cast m;
      }
      flash.Lib.current.addChild(t);
      all.push(t);
    }
    var out = new TextField();
    out.x = 10;
    out.y = 210;
    out.width = 300;
    out.height = 26;
    out.selectable = false;
    flash.Lib.current.addChild(out);
    s.addEventListener("enterFrame", function(_) {
      var f:Dynamic = s.focus,
        d = f == null ? "none" : f.name
          + " "
          + f.selectionBeginIndex
          + "-"
          + f.selectionEndIndex
          + " caret "
          + f.caretIndex
          + " '"
          + f.text
          + "'";
      if (d != last) {
        last = d;
        out.text = d;
        haxe.Log.trace(d);
      }
    });
  }
}
