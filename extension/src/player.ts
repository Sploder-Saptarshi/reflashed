// The extension's own player page: a movie by its address (player.html#https://...swf, where .swf addresses are sent),
// or a file from the computer. In a page's frame (page/wasm.ts, Firefox) the address is JSON with the page's
// parameters.
//
// A movie here must not get the extension's rights: it loads by policy.ts with the rights of the site it came from, and
// it has no scripts to call.

import { toBase64 } from '../../src/common/base64';
import type { ReflashedConfig, ReflashedGlobal } from '../../src/element/options/config';
import type { ReflashedPlayer } from '../../src/element/player-element';
import type { Fetch } from '../../src/player/options';
import { byId } from './dom';
import { errorText, makeResponse } from './messages';
import { fetchByRules, type Requester } from './policy';
import { getSettings } from './settings';
import { followTheme } from './theme';

/** What the address says when a page's frame shows this. */
export interface FrameRequest {
  url: string;
  /** The movie's HTML parameters. */
  params: Record<string, unknown>;
  /** Options of the page's player. */
  set: Record<string, unknown>;
}

type Movie = Parameters<ReflashedPlayer['load']>[0];

let player: ReflashedPlayer | null = null;
let originalSize = false;

followTheme();

const elementReady = (async () => {
  const { opts } = await getSettings();
  window.Reflashed = {
    config: {
      publicPath: 'player/',
      polyfills: false,
      spoofPlugin: false,
      autoplay: 'on',
      globalSettings: () => chrome.runtime.openOptionsPage(),
      allowFullScreen: 'true',
      allowFullScreenInteractive: 'true',
      ...opts,
      allowScriptAccess: 'never',
    } as Partial<ReflashedConfig>,
  } as ReflashedGlobal;

  await new Promise((resolve, reject) => {
    const script = document.createElement('script');
    script.src = 'player/reflashed.js';
    script.onload = resolve;
    script.onerror = reject;
    document.body.append(script);
  });
})();

/** fetch() for a movie from this address, or for a file of this computer. */
function movieFetch(address?: string): Fetch {
  const from: Requester = {
    origin: address ? new URL(address).origin : 'null',
    own: true,
    tab: { id: 'player' },
    documentId: crypto.randomUUID(),
  };

  return async (url, init = {}) => {
    const sent = init.body ? new Uint8Array(await new Response(init.body).arrayBuffer()) : null;

    const { body, ...head } = await fetchByRules(
      {
        url: new URL(url, address).href,
        method: init.method,
        headers: { ...(init.headers as Record<string, string>) },
        body: sent ? toBase64(sent) : undefined,
      },
      from,
    );
    return makeResponse(head, body, init.method);
  };
}

/** The movie's own size, or all of the stage. A movie that is larger than the stage is scaled down into it. */
function fitPlayer(): void {
  const size = player?.metadata;
  if (player && size) {
    const stage = byId('stage');
    const scale = Math.min(1, stage.clientWidth / size.w, stage.clientHeight / size.h);
    player.style.cssText = originalSize ? `width:${size.w * scale}px;height:${size.h * scale}px` : '';
    byId('size').textContent = originalSize ? 'Fit the window' : 'Original size';
  }
}

interface ShowOptions {
  /** The movie's address on the web. */
  address?: string;
  set?: Record<string, unknown>;
  params?: Record<string, unknown>;
}

async function show(movie: Movie, name: string, { address, set, params }: ShowOptions = {}): Promise<void> {
  await elementReady;
  player?.destroy();
  player?.remove();
  byId('drop').hidden = true;
  byId('err').textContent = '';
  byId('name').textContent = document.title = name;

  player = window.Reflashed!.createPlayer({
    ...(address ? { pageUrl: address, baseUrl: address } : {}),
    ...set,
    fetch: movieFetch(address),
  });
  byId('stage').append(player);
  player.addEventListener('loadedmetadata', fitPlayer);
  try {
    const current = player;
    await current.load(movie, { params: { ...params, allowscriptaccess: 'never' } });
    byId('size').hidden = byId('full').hidden = false;
    current.canvas?.focus();
  } catch {
    // the player shows it
  }
}

async function openFile(file: File | null | undefined): Promise<void> {
  if (file) {
    const bytes = new Uint8Array(await file.arrayBuffer());
    await show({ bytes, name: file.name, url: 'file:///' + encodeURIComponent(file.name) }, file.name);
  }
}

async function openAddress(): Promise<void> {
  const hash = location.href.split('#').slice(1).join('#');
  if (!hash) {
    return;
  }

  let address = hash;
  let frame: Partial<FrameRequest> = {};
  if (/^(%7B|\{)/i.test(hash)) {
    try {
      frame = JSON.parse(decodeURIComponent(hash));
    } catch {
      return;
    }

    address = String(frame.url);
    document.body.classList.add('frame');
    byId('drop').hidden = true;
  }

  try {
    const url = new URL(address);
    const bytes = await download(url);
    const name = decodeURIComponent(url.pathname.split('/').pop()!) || url.hostname;
    await show({ bytes, name, url: url.href }, name, {
      address: url.href,
      set: frame.set,
      params: frame.params,
    });
  } catch (e) {
    byId('drop').hidden = false;
    byId('err').textContent = `${address}: ${errorText(e)}`;
  }
}

async function download(url: URL): Promise<Uint8Array> {
  if (!/^https?:$/.test(url.protocol)) {
    throw new Error('only http and https addresses open here');
  }

  const response = await fetch(url, { credentials: 'include' });
  if (!response.ok) {
    throw new Error('the site answers with error ' + response.status);
  }

  const bytes = new Uint8Array(await response.arrayBuffer());
  if (!/^[FCZ]WS/.test(String.fromCharCode(...bytes.subarray(0, 3)))) {
    throw new Error('this is not a Flash movie');
  }

  return bytes;
}

const fileInput = byId<HTMLInputElement>('file');
byId('pick').onclick = () => fileInput.click();
fileInput.onchange = () => {
  void openFile(fileInput.files?.[0]);
  fileInput.value = '';
};

byId('size').onclick = () => {
  originalSize = !originalSize;
  fitPlayer();
};
byId('full').onclick = () => player?.requestFullscreen();
new ResizeObserver(fitPlayer).observe(byId('stage')); // the window changes its size

addEventListener('dragover', (e) => e.preventDefault());
addEventListener('drop', (e) => {
  e.preventDefault();
  void openFile(e.dataTransfer?.files[0]);
});
addEventListener('hashchange', openAddress);
void openAddress();
