// The ActionScript 2 movies of the corpus: T.as, then as2_*.as, in one frame.

import { readFileSync } from 'node:fs';
import {
  actions,
  backgroundColour,
  box,
  exportSymbol,
  movie,
  movieClip,
  place,
  showFrame,
  type Tag,
} from '../../../lib/swf/writer';
import { fromRoot } from '../../../../scripts/paths';

const source = (name: string) => readFileSync(fromRoot(`tests/movies/corpus/src/${name}.as`), 'utf8');

const movieOf = (name: string, version: number, symbols: Tag[] = []) =>
  movie({ version }, [
    backgroundColour(0x336699),
    ...symbols,
    actions(source('T') + source(name)),
    showFrame,
  ]);

const redSquare = [
  box(11, 20, 20, 0xff0000),
  movieClip(10, [place({ id: 11, depth: 1 }), showFrame]),
  exportSymbol(10, 'square'),
];

export const as2Movies = {
  as2_v6: movieOf('as2_v6', 6),
  as2_v7: movieOf('as2_v7', 7, redSquare),
  as2_v8_bd: movieOf('as2_v8_bd', 8),
  as2_v8_filt: movieOf('as2_v8_filt', 8),
};
