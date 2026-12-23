// SWF 8: filters, blend mode, cacheAsBitmap, scale9Grid, colour transform, gradient fill; and XML
_root.createEmptyMovieClip('square', 1);
var square = _root.square;
square.beginFill(0xff0000, 100);
square.lineTo(50, 0);
square.lineTo(50, 50);
square.endFill();

square.filters = [
  new flash.filters.DropShadowFilter(4, 45, 0, 1, 4, 4),
  new flash.filters.GlowFilter()
];
check(square.filters.length == 2, 1);
square.blendMode = 'multiply';
square.cacheAsBitmap = true;
square.scale9Grid = new flash.geom.Rectangle(5, 5, 10, 10);
square.transform.colorTransform = new flash.geom.ColorTransform(0.5, 1, 1, 1, 0, 0, 0, 0);
check(square.transform.colorTransform.redMultiplier < 0.6, 2);

var xml = new XML('<a><b k="v">t</b></a>');
check(xml.firstChild.nodeName == 'a', 3);
check(xml.firstChild.firstChild.nodeName == 'b', 4);

_root.createEmptyMovieClip('gradient', 2);
var box = { matrixType: 'box', x: 0, y: 0, w: 100, h: 100, r: 0 };
_root.gradient.beginGradientFill('linear', [0xff0000, 0x0000ff], [100, 100], [0, 255], box);
_root.gradient.lineTo(100, 0);
_root.gradient.lineTo(100, 100);
_root.gradient.endFill();

var noSound = new Sound();
check(System.capabilities.version.length > 0, 5);
pass();
