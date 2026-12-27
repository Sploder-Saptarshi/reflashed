// Publishes Chromium's fake camera and microphone to an RTMP server through the socket proxy, and looks at the stream
// with ffmpeg.

import { execFile, execFileSync, spawn, type ChildProcess } from 'node:child_process';
import { mkdtemp, rm, writeFile } from 'node:fs/promises';
import { createRequire } from 'node:module';
import { connect, createServer, type AddressInfo } from 'node:net';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { promisify } from 'node:util';
import { parseOptions, serve } from '../../scripts/socket-proxy';
import { AUTOPLAY, chromiumWith } from '../lib/browser';
import { hasProgram } from '../lib/programs';
import { expect, test } from '../lib/test';

const SECONDS = 4;

const run = promisify(execFile);
const mediaServer = createRequire(import.meta.url).resolve('node-media-server/bin/app.js');

interface Stream {
  codec_name: string;
  profile?: string;
  width?: number;
  height?: number;
  sample_rate?: string;
  nb_read_frames: string;
}

function readStreams(file: string): Stream[] {
  const report = execFileSync('ffprobe', [
    ...['-v', 'error', '-count_frames', '-of', 'json'],
    ...['-show_entries', 'stream=codec_name,profile,width,height,sample_rate,nb_read_frames'],
    file,
  ]);
  return JSON.parse(report.toString()).streams;
}

/** A port that nothing has: the media server cannot be asked which one it took. */
const freePort = () =>
  new Promise<number>((resolve) => {
    const server = createServer().listen(0, '127.0.0.1', () => {
      const { port } = server.address() as AddressInfo;
      server.close(() => resolve(port));
    });
  });

const canConnect = (port: number) =>
  new Promise<void>((resolve, reject) => {
    const socket = connect(port, '127.0.0.1', () => {
      socket.destroy();
      resolve();
    });
    socket.on('error', reject);
  });

const VIDEO = { width: 320, height: 240 };
const SORENSON = { codec_name: 'flv1', ...VIDEO };

const CASES: { codec: string; video: Partial<Stream>; audio: Partial<Stream>; withoutEncoder?: boolean }[] = [
  { codec: 'nelly', video: SORENSON, audio: { codec_name: 'nellymoser', sample_rate: '22050' } },
  { codec: 'speex', video: SORENSON, audio: { codec_name: 'speex', sample_rate: '16000' } },
  {
    codec: 'h264',
    video: { codec_name: 'h264', profile: 'Constrained Baseline', ...VIDEO },
    audio: { codec_name: 'nellymoser' },
  },
  {
    codec: 'main',
    video: { codec_name: 'h264', profile: 'Main', ...VIDEO },
    audio: { codec_name: 'nellymoser' },
  },
  // a browser without WebCodecs sends Sorenson's codec
  { codec: 'h264', video: SORENSON, audio: { codec_name: 'nellymoser' }, withoutEncoder: true },
];

test.use({
  ownBrowser: chromiumWith(AUTOPLAY, '--use-fake-device-for-media-stream', '--use-fake-ui-for-media-stream'),
});

let rtmp: ChildProcess;
let rtmpPort: number;
let folder: string;

test.skip(!hasProgram('ffmpeg') || !hasProgram('ffprobe'), 'needs ffmpeg and ffprobe');

// one for each test: it gives the codec of an earlier stream to the next of the same name
test.beforeEach(async () => {
  folder = await mkdtemp(path.join(tmpdir(), 'reflashed-publish-'));
  const config = path.join(folder, 'config.json');
  rtmpPort = await freePort();
  await writeFile(config, JSON.stringify({ bind: '127.0.0.1', rtmp: { port: rtmpPort } }));
  rtmp = spawn(process.execPath, [mediaServer, '--config', config], { cwd: folder, stdio: 'ignore' });
  await expect(() => canConnect(rtmpPort)).toPass({ timeout: 20_000 });
});

test.afterEach(async () => {
  rtmp.kill();
  await rm(folder, { recursive: true, force: true });
});

for (const { codec, video, audio, withoutEncoder = false } of CASES) {
  test(`${codec}${withoutEncoder ? ' without VideoEncoder' : ''}`, async ({ page, server }) => {
    const file = path.join(folder, 'stream.flv');
    const proxy = await serve(parseOptions(['--listen', '0', '--allow', `localhost:${rtmpPort}`, '--quiet']));
    const { port } = proxy.address() as AddressInfo;

    const config = {
      autoplay: 'on',
      camera: 'allow',
      socketProxy: `ws://127.0.0.1:${port}/{host}/{port}?tls={tls}`,
    };
    server.page(
      '/publish',
      `<!DOCTYPE html>
<script>
  ${withoutEncoder ? 'delete window.VideoEncoder;' : ''}
  window.Reflashed = { config: ${JSON.stringify(config)} };
</script>
<script src="/reflashed.js"></script>
<embed src="/movies/publish.swf" flashvars="server=rtmp://localhost:${rtmpPort}/live&codec=${codec}" allowscriptaccess="always" width="550" height="400">`,
    );

    try {
      const published = page.waitForEvent('console', (message) =>
        message.text().includes('NetStream.Publish.Start'),
      );
      await page.goto(server.url('/publish'));
      await published;
      const input = `rtmp://127.0.0.1:${rtmpPort}/live/test${codec}`;
      await run('ffmpeg', ['-y', '-v', 'error', '-t', String(SECONDS), '-i', input, '-c', 'copy', file], {
        timeout: 30_000,
      });

      const streams = readStreams(file);
      const [gotVideo, gotAudio] = ['width', 'sample_rate'].map((field) =>
        streams.find((stream) => Number(stream[field as keyof Stream]) > 0),
      );
      expect(gotVideo).toMatchObject(video);
      expect(Number(gotVideo!.nb_read_frames)).toBeGreaterThan(SECONDS * 5);
      expect(gotAudio).toMatchObject(audio);
      expect(Number(gotAudio!.nb_read_frames)).toBeGreaterThan(SECONDS * 10);
    } finally {
      proxy.closeAllConnections();
      proxy.close();
    }
  });
}
