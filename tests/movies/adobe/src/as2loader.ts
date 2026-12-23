// tests/movies/adobe/as2loader.swf: an ActionScript 2 movie that puts an ActionScript 3 one in its own place.

import { actions, backgroundColour, movie, showFrame } from '../../../lib/swf/writer';

export const as2loader = movie({ version: 7, width: 400, height: 400, framesPerSecond: 24 }, [
  backgroundColour(0xffffff),
  actions(`
    trace('a');
    loadMovieNum('as3child.swf', 0);
  `),
  showFrame,
]);
