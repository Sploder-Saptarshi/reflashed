// A drag that leaves the player. drag.txt and drag2.txt are what Adobe's Flash Player 32 for Windows traced for these
// steps: "# <step>", then its lines.

import { readFileSync } from 'node:fs';
import { fromRoot } from '../../scripts/paths';
import { waitForTurns } from '../lib/stage';
import { expect, test } from '../lib/test';

const STEPS = [
  [50, 50],
  [120, 120],
  'down',
  [160, 130],
  [250, 130],
  [300, 130],
  [400, 140],
  [500, 300],
  [200, 130],
  [400, 130],
  'up outside',
  [450, 130],
  [200, 150],
  [100, 100],
  'down',
  [150, 150],
  'up inside',
  [180, 180],
  [500, 200],
] as const;

/** The one difference: the target of the move in which the dragged square arrives under the pointer. */
const asRecorded = (line: string) => line.replace('mouseMove stage 300,130', 'mouseMove root 300,130');
const byStep = (lines: string[]) =>
  lines
    .join('\n')
    .split(/^# .*$/m)
    .map((step) => step.trim().split('\n').sort());

const page320x240 = (swf: string) => `<!DOCTYPE html>
<body style="margin: 0">
<script src="/reflashed.js"></script>
<script>
  window.traced = [];
  const player = Reflashed.createPlayer({ autoplay: 'on', trace: true });
  player.style.cssText = 'position: absolute; left: 0; top: 0; width: 320px; height: 240px';
  player.addEventListener('reflashed-trace', (e) => {
    traced.push(...e.detail.split(/[\\r\\n]+/).map((line) => line.trim()).filter(Boolean));
  });
  document.body.append(player);
  player.load('${swf}');
</script>`;

for (const [movie, language] of [
  ['drag', 'ActionScript 3'],
  ['drag2', 'ActionScript 2'],
]) {
  test(`dragging out of the player, ${language}`, async ({ page, server }) => {
    server.page('/drag', page320x240(`/movies/${movie}.swf`));
    await page.goto(server.url('/drag'));
    await page.waitForFunction(() => window.traced.includes('ready'), null, { timeout: 45_000 });
    await waitForTurns(page);
    await page.evaluate(() => {
      window.traced.length = 0;
    });

    for (const step of STEPS) {
      if (step === 'down') {
        await page.mouse.down();
      } else if (typeof step === 'string') {
        await page.mouse.up();
      } else {
        await page.mouse.move(step[0], step[1]);
      }

      // what a step makes the movie do, at once or in its next frame, comes before the step's name
      await waitForTurns(page);
      const name = typeof step === 'string' ? step : step.join(' ');
      await page.evaluate((line) => window.traced.push(line), `# ${name}`);
    }

    const recorded = readFileSync(fromRoot(`tests/movies/${movie}.txt`), 'utf8');
    const traced = (await page.evaluate(() => window.traced)).map(asRecorded);
    expect(byStep(traced)).toEqual(byStep(recorded.split('\n').filter(Boolean)));
  });
}
