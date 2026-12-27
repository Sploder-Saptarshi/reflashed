// AAC and MP3 sound (native/codecs/) in an FLV that videostart.swf plays: each side has its tone, whatever the rate and
// however many channels were folded down to two.

import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import { EmbeddedMovie } from '../lib/embed';
import { hasProgram } from '../lib/programs';
import { expect, test } from '../lib/test';

test.skip(!hasProgram('ffmpeg'), 'needs ffmpeg');

const LEFT = 440;
const RIGHT = 1000;
const RATE = 44_100;

/** Keeps what the player gives the browser to play. */
const LISTEN = `
  window.heard = [[], []];
  const { start } = AudioBufferSourceNode.prototype;
  AudioBufferSourceNode.prototype.start = function (...when) {
    heard.forEach((side, channel) => side.push(...this.buffer.getChannelData(channel)));
    start.apply(this, when);
  };`;

declare global {
  interface Window {
    heard: [number[], number[]];
  }
}

const sine = (frequency: number) => `0.4*sin(2*PI*${frequency}*t)`;

/** From how often the wave rises through 0. */
function frequencyOf(samples: number[]): number {
  const rises = samples.flatMap((sample, i) => (i && samples[i - 1] < 0 && sample >= 0 ? [i] : []));
  return ((rises.length - 1) * RATE) / (rises.at(-1)! - rises[0]);
}

const AAC = ['-c:a', 'aac', '-b:a', '256k'];
const MP3 = ['-c:a', 'libmp3lame', '-b:a', '128k'];

for (const { name, codec, rate, layout, channels } of [
  { name: 'AAC', codec: AAC, rate: 44_100, layout: 'stereo', channels: [LEFT, RIGHT] },
  { name: 'AAC of another rate', codec: AAC, rate: 32_000, layout: 'stereo', channels: [LEFT, RIGHT] },
  { name: 'mono AAC', codec: AAC, rate: 22_050, layout: 'mono', channels: [LEFT] },
  // front left and right, centre, low frequencies, surrounds
  {
    name: 'AAC of six channels',
    codec: AAC,
    rate: 48_000,
    layout: '5.1',
    channels: [LEFT, RIGHT, 0, 0, LEFT, RIGHT],
  },
  { name: 'MP3', codec: MP3, rate: 44_100, layout: 'stereo', channels: [LEFT, RIGHT] },
  { name: 'mono MP3 of another rate', codec: MP3, rate: 22_050, layout: 'mono', channels: [LEFT] },
]) {
  test(name, async ({ page, server }, testInfo) => {
    const clip = testInfo.outputPath('clip.flv');
    const waves = channels.map(sine).join('|');
    execFileSync('ffmpeg', [
      ...['-v', 'error', '-f', 'lavfi', '-i', `aevalsrc=${waves}:s=${rate}:c=${layout}:d=3`],
      ...['-f', 'lavfi', '-i', 'color=size=64x48:rate=25:duration=3'],
      ...codec,
      ...['-c:v', 'flv1', clip],
    ]);
    server.on('/movies/videostart.flv', (_request, response) => response.end(readFileSync(clip)));

    const size = { width: 320, height: 240, script: LISTEN };
    await EmbeddedMovie.open(page, server, '/movies/videostart.swf', size);
    const heard = () =>
      page.evaluate(() =>
        window.heard.map((side) =>
          side.slice(side.findIndex((sample) => Math.abs(sample) > 0.05)).slice(4000, 24_000),
        ),
      );
    await expect.poll(async () => (await heard())[0].length, { timeout: 15_000 }).toBe(20_000);

    const [left, right] = (await heard()).map(frequencyOf);
    expect(left).toBeCloseTo(channels[0], -1);
    expect(right).toBeCloseTo(channels[1] ?? channels[0], -1);
  });
}
