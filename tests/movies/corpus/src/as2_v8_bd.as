// SWF 8: BitmapData, and a filter on it
var picture = new flash.display.BitmapData(32, 32, false, 0xff0000);
check(picture.getPixel(5, 5) == 0xff0000, 1);
picture.fillRect(new flash.geom.Rectangle(0, 0, 8, 8), 0x00ff00);
check(picture.getPixel(2, 2) == 0x00ff00, 2);

var blur = new flash.filters.BlurFilter(4, 4, 1);
picture.applyFilter(picture, picture.rectangle, new flash.geom.Point(0, 0), blur);
picture.perlinNoise(8, 8, 2, 5, false, true, 7, false);

var copy = picture.clone();
check(copy.width == 32, 3);
_root.createEmptyMovieClip('holder', 1);
_root.holder.attachBitmap(picture, 1);
check(_root.holder._width == 32, 4);
copy.draw(_root.holder);
copy.dispose();
pass();
