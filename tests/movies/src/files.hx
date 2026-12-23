// movie: swf=11 size=300:100 fps=12
// File dialogs: FileReference.browse, load, save, download, upload and FileReferenceList
// (tests/player/files.spec.ts). Columns of 50 pixels: open, save, cancel, several, download, upload.
import flash.events.*;
import flash.net.*;

class Main {
  static function t(s:Dynamic)
    untyped __global__["trace"](s);

  static var all = [
    "select",
    "cancel",
    "open",
    "complete",
    "ioError",
    "securityError",
    "httpStatus",
    "uploadCompleteData"
  ];

  static function on(d:EventDispatcher, more:Event->Void)
    for (n in all)
      d.addEventListener(n, function(e:Event) {
        t(n
          + (n == "httpStatus" ? " " + untyped e.status : n == "uploadCompleteData" ? " "
            + untyped e.data : ""));
        more(e);
      });

  static var loaded:flash.utils.ByteArray;

  static function main() {
    var last:FileReference = null, st = flash.Lib.current.stage;
    st.scaleMode = flash.display.StageScaleMode.NO_SCALE;
    st.align = flash.display.StageAlign.TOP_LEFT;
    var bg = new flash.display.Sprite();
    bg.graphics.beginFill(0xeeeeee);
    bg.graphics.drawRect(0, 0, 300, 100);
    flash.Lib.current.addChild(bg);
    try {
      t(new FileReference().browse());
    } catch (e:flash.errors.Error)
      t("without a click: " + e.errorID);
    st.addEventListener("click", function(e:MouseEvent) {
      var f = new FileReference();
      switch (Std.int(e.stageX / 50)) {
        case 0:
          last = f;
          on(f, function(e) switch (e.type) {
            case "select":
              t(f.name + " " + f.size + " " + f.type + " " + f.modificationDate.getTime());
              f.load();
            case "complete":
              if (f.data == loaded) return;
              var d = loaded = f.data;
              t("data " + d.length + ": " + d.readUTFBytes(5) + " " + d[d.length - 1]);
          });
          t(f.browse([new FileFilter("Text", "*.txt;*.md"), new FileFilter("Pictures", "*.png")]));
          try
            f.browse()
          catch (e:flash.errors.Error)
            t("twice: " + e.errorID);
        case 1:
          var b = new flash.utils.ByteArray();
          b.length = 300000;
          b[299999] = 7;
          b.writeUTFBytes("saved");
          on(f, function(e) if (e.type == "select" || e.type == "complete") t(f.name));
          f.save(b, "game.sav");
        case 2:
          on(f, function(_) {});
          f.browse();
        case 3:
          var l = new FileReferenceList();
          on(l,
            function(_) t([for (i in 0...l.fileList.length) l.fileList[i].name
              + " "
              + l.fileList[i].size].join(", ")));
          l.browse();
        case 4:
          on(f, function(_) {});
          f.download(new URLRequest("/down"), "got.txt");
        case 5: last.upload(new URLRequest("/up"));
      }
    });
    t("end");
  }
}
