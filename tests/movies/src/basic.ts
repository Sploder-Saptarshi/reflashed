// One small movie for each basic thing that Flash draws or plays: tests/movies/{shapes,anim,as2,bitmap,text,sound}.swf

import {
  actions,
  backgroundColour,
  bitmap,
  box,
  change,
  font,
  movie,
  place,
  polygon,
  remove,
  showFrame,
  sound,
  startSound,
  textField,
} from '../../lib/swf/writer';

const RED = 0xff0000;
const GREEN = 0x00c800;
const BLUE = 0x0000ff;
const WHITE = 0xffffff;
const version = 9;

const shapes = movie({ version }, [
  backgroundColour(0xf0f0c8),
  box(1, 100, 60, RED, { width: 3, colour: BLUE }),
  polygon(2, {
    points: [
      [40, 0],
      [80, 80],
      [0, 80],
    ],
    fill: GREEN,
    line: { width: 2, colour: 0 },
  }),
  box(3, 50, 50, { rgb: BLUE, alpha: 128 }),
  place({ id: 1, depth: 1, x: 20, y: 20 }),
  place({ id: 2, depth: 2, x: 150, y: 100 }),
  place({ id: 3, depth: 3, x: 80, y: 60, scale: 1 }),
  showFrame,
]);

const anim = movie({ version }, [
  backgroundColour(WHITE),
  box(1, 40, 40, RED),
  box(2, 60, 30, BLUE),
  place({ id: 1, depth: 1, x: 10, y: 10 }),
  showFrame,
  change(1, { x: 80, y: 40 }),
  showFrame,
  place({ id: 2, depth: 2, x: 150, y: 120 }),
  remove(1),
  showFrame,
  change(2, { x: 200, y: 180 }),
  actions('stop()'),
  showFrame,
]);

const as2 = movie({ version }, [
  backgroundColour(0xe6e6ff),
  actions(`
    trace('hello from as2');
    beginFill(0x00aa33, 100);
    moveTo(20, 20);
    lineTo(200, 30);
    lineTo(120, 200);
    lineTo(20, 20);
    endFill();
    stop();
  `),
  showFrame,
]);

const bitmapMovie = movie({ version }, [
  backgroundColour(WHITE),
  bitmap(1, 32, 32, (x, y) => {
    const isOpaque = ((x >> 2) + (y >> 2)) % 5 !== 0;
    return [(x * 8) & 255, (y * 8) & 255, 128 + ((x ^ y) % 100), isOpaque ? 255 : 128];
  }),
  box(2, 128, 96, { bitmap: 1, scale: 1 }),
  place({ id: 2, depth: 1, x: 30, y: 30 }),
  showFrame,
]);

const text = movie({ version }, [
  backgroundColour(WHITE),
  font(5, 'T', {
    A: [
      [0, 0],
      [700, 0],
      [700, -800],
      [0, -800],
    ],
    B: [
      [0, 0],
      [350, -800],
      [700, 0],
    ],
  }),
  textField(6, { width: 200, height: 60, font: 5, size: 40, colour: 0xc80000, text: 'ABBA' }),
  place({ id: 6, depth: 1, x: 20, y: 30 }),
  showFrame,
]);

const oneSecondOfA = Array.from({ length: 22050 }, (_, i) =>
  Math.trunc(12000 * Math.sin((2 * Math.PI * 440 * i) / 22050)),
);

const soundMovie = movie({ version }, [
  backgroundColour(WHITE),
  box(1, 100, 60, GREEN),
  sound(1, oneSecondOfA),
  place({ id: 1, depth: 1, x: 20, y: 20 }),
  startSound(1),
  showFrame,
]);

export const basicMovies = { shapes, anim, as2, bitmap: bitmapMovie, text, sound: soundMovie };
