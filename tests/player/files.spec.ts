// File dialogs, with the browser's own file picker. files.swf has a row of six buttons, 50 pixels wide each.
// And the files a movie keeps between visits.

import { readFileSync, utimesSync, writeFileSync } from 'node:fs';
import type { HostContext } from '../../src/player/host/context';
import type { Files } from '../../src/player/host/files/app-bundle';
import { createStorage } from '../../src/player/host/files/storage';
import { EmbeddedMovie } from '../lib/embed';
import { readBody } from '../lib/server';
import { expect, test } from '../lib/test';

const BUTTONS = ['open', 'save', 'cancel', 'openMany', 'download', 'upload'] as const;

test('open, save, download and upload', async ({ page, server }, testInfo) => {
  const file = (name: string, data: string | Buffer) => {
    const path = testInfo.outputPath(name);
    writeFileSync(path, data);
    return path;
  };

  const contents = Buffer.alloc(200_000, 1);
  contents.write('hello');
  contents[contents.length - 1] = 9;
  const note = file('note.txt', contents);
  utimesSync(note, 1.6e9, 1.6e9);
  const picture = file('b.png', 'xyz');

  let uploaded: { type: string; body: string } | null = null;
  server.on('/movies/down', (_request, response) => response.end('from the server'));
  server.on('/movies/up', async (request, response) => {
    uploaded = {
      type: request.headers['content-type']!,
      body: (await readBody(request)).toString('latin1'),
    };
    response.end('thanks');
  });
  for (const name of ['down', 'up']) {
    server.on(`/${name}`, (request, response, url) => {
      response.writeHead(307, { location: `/movies/${name}${url.search}` }).end();
      return request.resume();
    });
  }

  const movie = await EmbeddedMovie.open(page, server, '/movies/files.swf', {
    width: 300,
    height: 100,
    // no test can drive the browser's save dialog, so saving takes the way of a download
    script: 'delete window.showSaveFilePicker;',
  });
  const press = (button: (typeof BUTTONS)[number]) => movie.click(50 * BUTTONS.indexOf(button) + 25, 50);

  await test.step('no dialog without a click (#2176)', async () => {
    expect(await movie.traced()).toEqual(['without a click: 2176', 'end']);
  });

  await test.step('open and load', async () => {
    await movie.forget();
    const [chooser] = await Promise.all([page.waitForEvent('filechooser'), press('open')]);
    expect(await chooser.element().getAttribute('accept')).toBe('.txt,.md,.png');
    await chooser.setFiles(note);
    await movie.waitForTrace('data');
    expect(await movie.traced()).toEqual([
      'true',
      'twice: 2041',
      'select',
      'note.txt 200000 .txt 1600000000000',
      'open',
      'open',
      'complete',
      'data 200000: hello 9',
    ]);
  });

  await test.step('save', async () => {
    await movie.forget();
    const [download] = await Promise.all([page.waitForEvent('download'), press('save')]);
    await movie.waitForTrace('complete');
    expect(await movie.traced()).toEqual(['select', 'game.sav', 'open', 'complete', 'game.sav']);

    expect(download.suggestedFilename()).toBe('game.sav');
    const saved = readFileSync(await download.path());
    expect([saved.length, saved.at(-1), saved.toString('latin1', 0, 5)]).toEqual([300_000, 7, 'saved']);
  });

  await test.step('cancel', async () => {
    await movie.forget();
    const [chooser] = await Promise.all([page.waitForEvent('filechooser'), press('cancel')]);
    await chooser.element().dispatchEvent('cancel');
    await movie.waitForTrace('cancel');
    expect(await movie.traced()).toEqual(['cancel']);
  });

  await test.step('several files', async () => {
    await movie.forget();
    const [chooser] = await Promise.all([page.waitForEvent('filechooser'), press('openMany')]);
    await chooser.setFiles([note, picture]);
    await movie.waitForTrace('note');
    expect(await movie.traced()).toEqual(['select', 'note.txt 200000, b.png 3']);
  });

  await test.step('download', async () => {
    await movie.forget();
    const [download] = await Promise.all([page.waitForEvent('download'), press('download')]);
    await movie.waitForTrace('complete');
    expect(await movie.traced()).toEqual(['select', 'open', 'complete']);
    expect(download.suggestedFilename()).toBe('got.txt');
    expect(readFileSync(await download.path(), 'latin1')).toBe('from the server');
  });

  await test.step('upload', async () => {
    await movie.forget();
    await press('upload');
    await movie.waitForTrace('uploadCompleteData');
    expect(await movie.traced()).toEqual(['open', 'complete', 'uploadCompleteData thanks']);

    expect(uploaded!.type).toMatch(/^multipart\/form-data; boundary=/);
    expect(uploaded!.body).toMatch(/name="Filename"\r\n\r\nnote\.txt/);
    expect(uploaded!.body).toMatch(/name="Filedata"; filename="note\.txt"/);
    expect(uploaded!.body.includes(contents.toString('latin1'))).toBe(true);
  });
});

test('a damaged entry of the store loses only itself', () => {
  const kept = new Map([
    ['reflashed:so:/Documents/#SharedObjects/a.sol', 'YQ=='],
    ['reflashed:so:/Documents/#SharedObjects/bad.sol', 'not base64!'],
    ['reflashed:so:/Documents/#SharedObjects/b.sol', 'Yg=='],
  ]);
  const added: string[] = [];
  const logged: string[] = [];
  const store = {
    get length() {
      return kept.size;
    },
    key: (i: number) => [...kept.keys()][i] ?? null,
    getItem: (key: string) => kept.get(key) ?? null,
    removeItem: (key: string) => void kept.delete(key),
  };
  const context = { options: { store, storeKey: 'movie' }, log: (text: string) => logged.push(text) };
  const files = { setOnChange: () => {}, add: (path: string) => added.push(path.split('/').pop()!) };

  createStorage(context as unknown as HostContext, files as unknown as Files).restore();

  expect(added).toEqual(['a.sol', 'b.sol']);
  expect(logged).toEqual([expect.stringContaining('bad.sol')]);
  expect(kept.size).toBe(3);
});
