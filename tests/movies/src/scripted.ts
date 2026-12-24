// The movies whose ActionScript 2 is in a file of its own: tests/movies/<name>.swf is made of <name>.as.

import { readFileSync } from 'node:fs';
import { fromRoot } from '../../../scripts/paths';
import {
  actions,
  backgroundColour,
  box,
  button,
  movie,
  movieClip,
  place,
  showFrame,
} from '../../lib/swf/writer';

const scripted = (name: string, colour = 0xffffff) =>
  movie({ version: 9 }, [
    backgroundColour(colour),
    actions(readFileSync(fromRoot('tests/movies/src', `${name}.as`), 'utf8')),
    showFrame,
  ]);

/** A hidden button that the onMouseDown of a clip shows under the mouse (tests/player/mouse.spec.ts). */
const shownButton = movie({ version: 8 }, [
  backgroundColour(0xffffff),
  box(1, 100, 100, 0xcc0000),
  button(2, 1, 'trace("press"); _root.answers._visible = false;'),
  movieClip(3, [place({ id: 2, depth: 1 }), showFrame]),
  movieClip(4, [showFrame]),
  place({ id: 3, depth: 1, x: 100, y: 50, name: 'answers' }),
  place({ id: 4, depth: 2, name: 'bubble' }),
  actions(`
    answers._visible = false;
    bubble.onMouseDown = function() { trace("mousedown"); _root.answers._visible = true; };
    trace("end");
    stop();`),
  showFrame,
]);

export const scriptedMovies = {
  shownbutton: shownButton,
  drag2: scripted('drag2', 0xe6e6ff),
  wheel2: scripted('wheel2'),
};
