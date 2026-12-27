// tests/movies/avm1/t_false.swf: ActionScript 1's `if` with a condition that does not hold. The movie goes to its red
// frame, and would go on to its green one if the condition held. (The as2 movies of the corpus show what does hold: they
// would pass just as well if every condition failed.)

import { actions, backgroundColour, box, change, movie, place, showFrame } from '../../lib/swf/writer';

export const avm1Movies = {
  t_false: movie({ version: 6 }, [
    backgroundColour(0x336699),
    actions(`
      gotoAndStop(2);
      if (!true) {
        gotoAndStop(3);
      }
      stop();
    `),
    showFrame,
    box(1, 320, 240, 0xcc0000),
    place({ id: 1, depth: 1 }),
    showFrame,
    box(2, 320, 240, 0x00cc00),
    change(1, { id: 2 }),
    showFrame,
  ]),
};
