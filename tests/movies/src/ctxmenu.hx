// movie: swf=32 size=320:240 fps=30
// right-click menus: left third a custom menu (one plain item, one disabled, one after a separator, built-ins
// hidden), middle an editable text field without a menu of its own, right the player's default menu
import flash.ui.*;
import flash.text.*;
import flash.events.*;
import flash.display.*;

class Main {
  static function box(x:Int, c:Int) {
    var s = new Sprite();
    s.graphics.beginFill(c);
    s.graphics.drawRect(0, 0, 100, 200);
    s.x = x;
    flash.Lib.current.addChild(s);
    return s;
  }

  static function main() {
    var tr = function(s:String) untyped __global__["trace"](s);
    var a = box(0, 0xcc8866), m = new ContextMenu();
    m.hideBuiltInItems();
    var i = new ContextMenuItem("Hello"),
      k = new ContextMenuItem("Off", false, false),
      l = new ContextMenuItem("After line", true);
    i.addEventListener(ContextMenuEvent.MENU_ITEM_SELECT,
      function(e:ContextMenuEvent) tr("pick "
        + e.target.caption
        + " "
        + (e.contextMenuOwner == a)
        + " "
        + (e.mouseTarget == a)));
    m.customItems = [i, k, l];
    m.addEventListener(ContextMenuEvent.MENU_SELECT,
      function(e:ContextMenuEvent) tr("select " + (e.contextMenuOwner == a)));
    a.contextMenu = m;
    var t = new TextField();
    t.type = TextFieldType.INPUT;
    t.border = true;
    t.x = 101;
    t.width = 98;
    t.height = 199;
    t.text = "edit me";
    flash.Lib.current.addChild(t);
    box(200, 0x88aacc);
  }
}
