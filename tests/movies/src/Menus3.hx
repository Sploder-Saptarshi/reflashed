// the ActionScript 3 movies of tests/windows/context-menus.spec.ts (-D b0 to b5)
import flash.ui.*;

class Menus3 {
  static function main() {
    var r = flash.Lib.current, m = new ContextMenu();
    r.graphics.beginFill(0xffc800);
    r.graphics.drawRect(0, 0, 550, 400);
    #if b1 r.stage.showDefaultContextMenu = false; #end
    #if (b2 || b3) m.hideBuiltInItems(); #end
    #if (b3 || b4) m.customItems.push(new ContextMenuItem("Hello")); #end
    #if b4 r.stage.showDefaultContextMenu = false; #end
    #if b5 m.builtInItems.zoom = false;
    m.builtInItems.quality = false;
    m.builtInItems.print = false; #end
    #if (b2 || b3 || b4 || b5) r.contextMenu = cast m; #end
  }
}
