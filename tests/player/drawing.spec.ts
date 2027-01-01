// Movies whose picture is known.

import { openMovie, stageState } from '../lib/stage';
import { expect, test } from '../lib/test';

const PICTURES: [movie: string, what: string, colour: number[]][] = [
  ['st3dtri60', 'Stage3D triangle', [64, 65, 127, 255]],
  ['st3dd', 'Stage3D clear', [26, 153, 51, 255]],
  ['st3dtex', 'Stage3D texture', [138, 159, 64, 255]],
  ['st3ddepth', 'Stage3D depth test', [0, 255, 0, 255]],
  ['st3dgreater', 'Stage3D depth cleared to 0', [0, 255, 0, 255]],
  ['cjktext', 'Chinese, Japanese and Korean device text', [0, 255, 0, 255]],
  // a condition that does not hold is not taken: the as2 movies of the corpus would pass if it were
  ['avm1/t_false', 'AVM1 false', [204, 0, 0, 255]],
];

for (const [movie, what, colour] of PICTURES) {
  test(what, async ({ page, server }) => {
    await openMovie(page, server, `/movies/${movie}.swf`);
    await expect.poll(async () => (await stageState(page)).pixel, { timeout: 45_000 }).toEqual(colour);
  });
}
