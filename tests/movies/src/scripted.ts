// The movies whose ActionScript 2 is in a file of its own: tests/movies/<name>.swf is made of <name>.as.

import { readFileSync } from 'node:fs';
import { fromRoot } from '../../../scripts/paths';
import { actions, backgroundColour, movie, showFrame } from '../../lib/swf/writer';

const scripted = (name: string, colour = 0xffffff) =>
  movie({ version: 9 }, [
    backgroundColour(colour),
    actions(readFileSync(fromRoot('tests/movies/src', `${name}.as`), 'utf8')),
    showFrame,
  ]);

export const scriptedMovies = {
  drag2: scripted('drag2', 0xe6e6ff),
  wheel2: scripted('wheel2'),
};
