// The start of an H.264 clip without B-frames. Its pictures come one by one from the first on, where the decode thread
// once slept for a second after the first (native/codecs/decode_thread.c).

import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import { EmbeddedMovie } from '../lib/embed';
import { hasProgram } from '../lib/programs';
import { expect, test } from '../lib/test';

test.skip(!hasProgram('ffmpeg'), 'needs ffmpeg');

test('an H.264 clip plays from its first picture on', async ({ page, server }, testInfo) => {
  const clip = testInfo.outputPath('clip.flv');
  execFileSync('ffmpeg', [
    ...['-v', 'error', '-f', 'lavfi', '-i', 'testsrc=size=320x240:rate=25:duration=3'],
    ...['-c:v', 'libx264', '-profile:v', 'baseline', '-pix_fmt', 'yuv420p', clip],
  ]);
  server.on('/movies/videostart.flv', (_request, response) => response.end(readFileSync(clip)));

  const movie = await EmbeddedMovie.open(page, server, '/movies/videostart.swf', { width: 320, height: 240 });
  const pictures = Number((await movie.traced())[0].replace('pictures ', ''));
  // of the 12 or 13 there are by then, fewer on a busy machine; one was all there was
  expect(pictures).toBeGreaterThan(4);
});
