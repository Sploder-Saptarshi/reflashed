// tests/movies/drag2.swf: the script is drag2.as.

import { readFileSync } from 'node:fs';
import { fromRoot } from '../../../scripts/paths';
import { actions, backgroundColour, movie, showFrame } from '../../lib/swf/writer';

export const drag2 = movie({ version: 9 }, [
  backgroundColour(0xe6e6ff),
  actions(readFileSync(fromRoot('tests/movies/src/drag2.as'), 'utf8')),
  showFrame,
]);
