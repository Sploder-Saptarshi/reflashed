// tests/movies/avm1/t_*.swf: single instructions of ActionScript 1. Each movie goes to its red frame, and to its green one when
// the condition holds (which it does not in t_false).

import { actions, backgroundColour, box, change, movie, place, showFrame } from '../../lib/swf/writer';

const conditions = {
  t_true: 'true',
  t_false: '!true',
  t_eq: '5 == 5',
  t_add: '2 + 3 == 5',
  t_var: 'x == 5',
  t_lt: '2 < 3',
  t_str: "'a' + 'b' == 'ab'",
};

const movieOf = (condition: string) =>
  movie({ version: 6 }, [
    backgroundColour(0x336699),
    actions(`
      x = 5;
      gotoAndStop(2);
      if (${condition}) {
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
  ]);

export const avm1Movies = Object.fromEntries(
  Object.entries(conditions).map(([name, condition]) => [name, movieOf(condition)]),
);
