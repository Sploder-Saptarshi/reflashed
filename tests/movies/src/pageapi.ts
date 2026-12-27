// tests/movies/pageapi.swf, for tests/element/flash-api.spec.ts: five frames and a movie clip of three, for the
// plug-in's JavaScript methods (SetVariable, GotoFrame, TGotoLabel, ...).

import {
  actions,
  backgroundColour,
  box,
  frameLabel,
  movie,
  movieClip,
  place,
  showFrame,
} from '../../lib/swf/writer';

export const pageapi = movie({ version: 7, width: 200, height: 100 }, [
  backgroundColour(0x336699),
  box(1, 50, 100, 0xff0000),
  box(2, 20, 20, 0x00ff00),
  movieClip(3, [
    place({ id: 2, depth: 1 }),
    actions('stop()'),
    showFrame,
    frameLabel('mid'),
    actions("set('/:midRan', 'yes')"),
    showFrame,
    showFrame,
  ]),
  place({ id: 1, depth: 1 }),
  place({ id: 3, depth: 2, x: 100, y: 10, name: 'clip' }),
  actions(`
    score = '5';
    one = '1';
    seen = given;
    loadVariables('vars.txt', '_level0');
    stop();
  `),
  showFrame,
  frameLabel('second'),
  showFrame,
  actions("three = 'yes'"),
  showFrame,
  frameLabel('fourth'),
  showFrame,
  actions('stop()'),
  showFrame,
]);
