// Movies whose picture is known.

import { openMovie, stageState } from '../lib/stage';
import { expect, test } from '../lib/test';

const PICTURES: [movie: string, what: string, colour: number[]][] = [
  ['st3dtri60', 'Stage3D triangle', [64, 65, 127, 255]],
  ['st3dd', 'Stage3D clear', [26, 153, 51, 255]],
  ['st3dtex', 'Stage3D texture', [138, 159, 64, 255]],
  ['st3ddepth', 'Stage3D depth test', [0, 255, 0, 255]],
  ['memchurn', '120 frames that each make megabytes of garbage', [34, 170, 34, 255]],
  ['avm1/t_true', 'AVM1 true', [0, 204, 0, 255]],
  ['avm1/t_false', 'AVM1 false', [204, 0, 0, 255]],
  ['avm1/t_eq', 'AVM1 equality', [0, 204, 0, 255]],
  ['avm1/t_lt', 'AVM1 comparison', [0, 204, 0, 255]],
  ['avm1/t_add', 'AVM1 addition', [0, 204, 0, 255]],
  ['avm1/t_str', 'AVM1 strings', [0, 204, 0, 255]],
  ['avm1/t_var', 'AVM1 variables', [0, 204, 0, 255]],
];

for (const [movie, what, colour] of PICTURES) {
  test(what, async ({ page, server }) => {
    await openMovie(page, server, `/movies/${movie}.swf`);
    await expect.poll(async () => (await stageState(page)).pixel, { timeout: 45_000 }).toEqual(colour);
  });
}
