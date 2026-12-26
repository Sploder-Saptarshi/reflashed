// tests/movies/threads.swf: random pictures, the same ones for the same FlashVars seed=<n>, and a checksum of each. The
// player with helper threads (native/platform/threads) must give those of the player without.
//   mxmlc -target-player=32.0 -swf-version=43 -output=tests/movies/threads.swf tests/movies/src/threads.as
package {
import flash.display.*;
import flash.events.Event;
import flash.filters.*;
import flash.geom.*;
import flash.text.*;

[SWF(width="700", height="600", frameRate="60", backgroundColor="#d8e0f0")]
public class threads extends Sprite {
  private static const FRAMES:int = 12;
  private static const BLEND_MODES:Array = [
    "normal", "layer", "multiply", "screen", "lighten", "darken", "difference", "add", "subtract", "invert", "alpha",
    "erase", "overlay", "hardlight"
  ];
  private static const QUALITIES:Array = [
    "low", "medium", "high", "best", "8x8", "8x8linear", "16x16", "16x16linear"
  ];

  private var state:uint;
  private var frame:int = 0;
  private var a:BitmapData;
  private var b:BitmapData;
  private var scene:Sprite = new Sprite();

  public function threads() {
    var seed:int = int(loaderInfo.parameters.seed);
    state = seed * 7919 + 1;
    a = new BitmapData(620, 520, true, 0);
    b = new BitmapData(620, 520, seed % 2 == 0, 0x80336699);
    addChild(scene);
    addEventListener(Event.ENTER_FRAME, onFrame);
  }

  private function onFrame(event:Event):void {
    if (frame % 6 == 0) {
      cloud(a);
      cloud(b);
    }
    frame++;

    for (var i:int = 0; i < 6; i++) {
      var what:String;
      try {
        what = changeBitmap();
      } catch (error:Error) {
        what = String(error);
      }
      trace("bitmap", frame, i, what, checksum(a), checksum(b));
    }

    stage.quality = QUALITIES[int(random(4))];
    makeScene();
    var picture:BitmapData = new BitmapData(700, 600, false, 0xd8e0f0);
    picture.draw(scene);
    trace("scene", frame, stage.quality, checksum(picture));

    if (frame == FRAMES) {
      removeEventListener(Event.ENTER_FRAME, onFrame);
      trace("done");
    }
  }

  private function checksum(bitmap:BitmapData):uint {
    var pixels:Vector.<uint> = bitmap.getVector(bitmap.rect), sum:uint = 1;
    for each (var pixel:uint in pixels) {
      sum = (sum ^ pixel) * 16777619;
    }
    return sum;
  }

  // ---- the choices

  private function random(limit:Number):Number {
    state ^= state << 13;
    state ^= state >>> 17;
    state ^= state << 5;
    return limit * (state / 4294967296);
  }

  private function chance(oneIn:int):Boolean {
    return int(random(oneIn)) == 0;
  }

  private function one(of:Array):* {
    return of[int(random(of.length))];
  }

  private function color():uint {
    return uint(random(0x1000000));
  }

  private function rectangle():Rectangle {
    return new Rectangle(int(random(200)) - 60, int(random(150)) - 60, 200 + int(random(500)), 100 + int(random(500)));
  }

  private function point():Point {
    return new Point(int(random(160)) - 60, int(random(160)) - 60);
  }

  private function matrix():Matrix {
    var result:Matrix = new Matrix();
    result.rotate(random(6.3));
    result.scale(.2 + random(3), .2 + random(3));
    result.translate(random(600), random(500));
    return result;
  }

  private function gradientBox():Matrix {
    var result:Matrix = new Matrix();
    result.createGradientBox(
      20 + random(700), 20 + random(600), random(6.3), random(300) - 100, random(300) - 100);
    return result;
  }

  private function colorTransform():ColorTransform {
    return new ColorTransform(
      random(1.5), random(1.5), random(1.5), .3 + random(.8),
      random(200) - 100, random(200) - 100, random(200) - 100, random(100) - 50);
  }

  // ---- bitmaps

  private function cloud(bitmap:BitmapData):void {
    bitmap.perlinNoise(20 + random(90), 20 + random(90), 3, int(random(9999)), false, true, 15, false);
    var grain:BitmapData = new BitmapData(90, 90, true, color() | 0x70000000);
    grain.noise(int(random(999)), 0, 255, 15);
    bitmap.copyPixels(grain, grain.rect, new Point(random(400), random(300)), null, null, true);
  }

  // A third of the time a bitmap is changed into itself
  private function changeBitmap():String {
    var source:BitmapData = one([a, b]), target:BitmapData = source;
    if (!chance(3)) {
      target = source == a ? b : a;
    }
    var suffix:String = source == target ? " onto itself" : "";

    switch (int(random(11))) {
      case 0: case 1: case 2: case 3:
        var filter:BitmapFilter = randomFilter();
        target.applyFilter(source, rectangle(), point(), filter);
        return String(filter) + suffix;
      case 4:
        target.copyPixels(source, rectangle(), point(), chance(2) ? a : null, point(), chance(2));
        return "copyPixels" + suffix;
      case 5:
        target.colorTransform(rectangle(), colorTransform());
        return "colorTransform";
      case 6:
        target.draw(
          source,
          chance(3) ? new Matrix(1, 0, 0, 1, int(random(90)) - 40, int(random(90)) - 40) : matrix(),
          chance(2) ? null : colorTransform(), one(BLEND_MODES), chance(2) ? null : rectangle(), chance(2));
        return "draw" + suffix;
      case 7:
        target.scroll(int(random(80)) - 40, int(random(80)) - 40);
        return "scroll";
      case 8:
        target.threshold(
          source, rectangle(), point(), one(["<", ">", "!="]), color(), color() | 0xff000000, 0xffff, chance(2));
        return "threshold" + suffix;
      case 9:
        target.merge(
          source, rectangle(), point(), int(random(256)), int(random(256)), int(random(256)), int(random(256)));
        return "merge" + suffix;
      default:
        var shape:Shape = new Shape(), quality:String = one(QUALITIES);
        drawShapes(shape.graphics);
        target.drawWithQuality(
          shape, chance(2) ? null : matrix(), chance(2) ? null : colorTransform(), one(BLEND_MODES), null, false,
          quality);
        return "drawWithQuality " + quality;
    }
  }

  // ---- filters

  private function blur():Number {
    return chance(3) ? int(random(120)) : random(40);
  }

  private function passes():int {
    return 1 + int(random(3));
  }

  private function randomFilter():BitmapFilter {
    const colors:Array = [color(), color(), color()], ratios:Array = [0, 128, 255];
    const place:String = one(["inner", "outer", "full"]);

    switch (int(random(9))) {
      case 0:
        return new BlurFilter(blur(), blur(), passes());
      case 1:
        return new GlowFilter(color(), random(1), blur(), blur(), random(6), passes(), chance(2), chance(4));
      case 2:
        return new DropShadowFilter(
          random(40), random(360), color(), random(1), blur(), blur(), random(4), passes(), chance(2), chance(4),
          chance(4));
      case 3:
        return new BevelFilter(
          random(20), random(360), color(), random(1), color(), random(1), blur(), blur(), random(4), passes(), place,
          chance(4));
      case 4:
        var numbers:Array = [];
        for (var i:int = 0; i < 20; i++) {
          numbers.push(i % 5 == 4 ? random(200) - 100 : i % 6 == 0 ? .5 + random(1) : random(1) - .5);
        }
        return new ColorMatrixFilter(numbers);
      case 5:
        var width:int = 1 + int(random(7)), height:int = 1 + int(random(7)), weights:Array = [];
        for (i = 0; i < width * height; i++) {
          weights.push(random(3) - 1);
        }
        return new ConvolutionFilter(
          width, height, weights, chance(2) ? 0 : 1 + random(9), random(60) - 30, chance(2), chance(2), color(),
          random(1));
      case 6:
        return new DisplacementMapFilter(
          one([a, b]), point(), one([1, 2, 4, 8]), one([1, 2, 4, 8]), random(200) - 100, random(200) - 100,
          one(["wrap", "clamp", "ignore", "color"]), color(), random(1));
      case 7:
        return new GradientGlowFilter(
          random(20), random(360), colors, [0, random(1), 1], ratios, blur(), blur(), random(4), passes(), place,
          chance(4));
      default:
        return new GradientBevelFilter(
          random(20), random(360), colors, [1, 0, 1], ratios, blur(), blur(), random(4), passes(), place, chance(4));
    }
  }

  // ---- shapes and text

  private function beginFill(graphics:Graphics):void {
    switch (int(random(3))) {
      case 0:
        graphics.beginFill(color(), chance(2) ? 1 : .2 + random(.8));
        break;
      case 1:
        graphics.beginGradientFill(
          one(["linear", "radial"]), [color(), color(), color()], [1, random(1), 1], [0, 60 + int(random(130)), 255],
          gradientBox(), one(["pad", "reflect", "repeat"]), one(["rgb", "linearRGB"]), random(2) - 1);
        break;
      default:
        graphics.beginBitmapFill(one([a, b]), matrix(), chance(2), chance(2));
    }
  }

  private function setLine(graphics:Graphics):void {
    graphics.lineStyle(
      chance(3) ? 0 : random(30), color(), .3 + random(.7), chance(2),
      one(["normal", "none", "horizontal", "vertical"]), one(["none", "round", "square"]),
      one(["miter", "round", "bevel"]));
    if (chance(3)) {
      graphics.lineGradientStyle("linear", [color(), color()], [1, 1], [0, 255], gradientBox());
    }
  }

  private function x():Number {
    return random(800) - 50;
  }

  private function y():Number {
    return random(700) - 50;
  }

  private function drawShapes(graphics:Graphics):void {
    for (var i:int = 0, count:int = 1 + int(random(5)); i < count; i++) {
      if (!chance(4)) {
        beginFill(graphics);
      }
      if (chance(2)) {
        setLine(graphics);
      }

      switch (int(random(6))) {
        case 0:
          graphics.drawRect(int(random(400)), int(random(300)), 100 + int(random(300)), 100 + int(random(300)));
          break;
        case 1:
          graphics.drawEllipse(random(400), random(300), 100 + random(400), 100 + random(400));
          break;
        case 2:
          graphics.drawRoundRect(
            random(400), random(300), 100 + random(300), 100 + random(300), random(90), random(90));
          break;
        default:
          graphics.moveTo(x(), y());
          for (var j:int = 0, lines:int = 3 + int(random(40)); j < lines; j++) {
            switch (int(random(3))) {
              case 0: graphics.lineTo(x(), y()); break;
              case 1: graphics.curveTo(x(), y(), x(), y()); break;
              default: graphics.cubicCurveTo(x(), y(), x(), y(), x(), y());
            }
          }
      }
      graphics.endFill();
      graphics.lineStyle();
    }
  }

  private function randomShape():Shape {
    var shape:Shape = new Shape();
    drawShapes(shape.graphics);
    return shape;
  }

  private function randomText():TextField {
    var field:TextField = new TextField(), text:String = "";
    for (var i:int = 0; i < 60; i++) {
      text += String.fromCharCode(97 + int(random(26))) + (chance(5) ? " " : "");
    }

    field.width = 500;
    field.height = 400;
    field.multiline = field.wordWrap = true;
    field.antiAliasType = one(["advanced", "normal"]);
    field.border = chance(2);
    field.background = chance(3);
    field.backgroundColor = color();
    field.defaultTextFormat = new TextFormat(
      one(["_sans", "_serif", "_typewriter"]), 8 + int(random(60)), color(), chance(2), chance(2), chance(4));
    field.text = text;
    field.x = random(200);
    field.y = random(200);
    if (chance(3)) {
      field.rotation = random(20) - 10;
    }
    return field;
  }

  private function makeScene():void {
    scene.removeChildren();
    var bitmap:Bitmap = new Bitmap(b, "auto", chance(2));
    if (chance(2)) {
      bitmap.transform.matrix = matrix();
    }
    scene.addChild(bitmap);

    for (var i:int = 0; i < 4; i++) {
      var object:DisplayObject = chance(4) ? randomText() : randomShape();
      if (chance(3)) {
        object.filters = chance(2) ? [randomFilter()] : [randomFilter(), randomFilter()];
      }
      if (chance(3)) {
        object.blendMode = one(BLEND_MODES);
      }
      if (chance(3)) {
        object.transform.colorTransform = colorTransform();
      }
      if (chance(4)) {
        object.cacheAsBitmap = true;
      }
      if (chance(6)) {
        object.scrollRect = rectangle();
      }
      scene.addChild(object);

      if (chance(5)) {
        var mask:Shape = randomShape();
        mask.cacheAsBitmap = object.cacheAsBitmap;
        scene.addChild(mask);
        object.mask = mask;
      }
    }
  }
}
}
