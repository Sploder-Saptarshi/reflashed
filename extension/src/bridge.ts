// The content script in the extension's own world: answers page.ts, which has none of the extension's rights (channel.ts).
// Compiling happens here because a page's Content-Security-Policy may forbid WebAssembly.

import { toBase64 } from '../../src/common/base64';
import { fetchBytesSync } from '../../src/common/fetch-sync';
import { answerQuestions } from './answering';
import type { PageFetchAnswer } from './channel';
import { collectParts, FETCH_PORT, type FetchPart, type FetchRequest, type Message } from './messages';

const assetUrl = (name: string) => chrome.runtime.getURL('player/assets/' + name);

function checkConnected(): void {
  if (!chrome.runtime?.id) {
    throw new Error('the extension was updated: reload the page');
  }
}

async function tellBackground<T extends object>(message: Message): Promise<T> {
  checkConnected();
  const answer = await chrome.runtime.sendMessage(message);
  if (answer?.error) {
    throw new Error(answer.error);
  }

  return answer;
}

async function fetchAsset(name: string): Promise<ArrayBuffer> {
  checkConnected();
  const response = await fetch(assetUrl(name));
  if (!response.ok) {
    throw new Error(`${name}: HTTP ${response.status}`);
  }

  return response.arrayBuffer();
}

/** Adds a script of the extension's to the page as an element: Firefox before 128 (legacy.ts). */
function addScript(file: string): Promise<void> {
  return new Promise((resolve, reject) => {
    const script = document.createElement('script');
    script.src = chrome.runtime.getURL(file);
    script.onload = () => {
      script.remove();
      resolve();
    };
    script.onerror = () => reject(new Error('Could not load ' + file));
    (document.head || document.documentElement).append(script);
  });
}

/** A request of a movie's, by the background script. */
function fetchInBackground(request: FetchRequest): Promise<PageFetchAnswer> {
  return new Promise((resolve, reject) => {
    checkConnected();
    const port = chrome.runtime.connect({ name: FETCH_PORT });
    const parts = collectParts();

    port.onDisconnect.addListener(() => reject(new Error('fetch failed')));
    port.onMessage.addListener((part: FetchPart) => {
      if ('error' in part) {
        reject(new Error(part.error));
        port.disconnect();
      } else if ('end' in part) {
        port.disconnect();
        resolve(parts.answer());
      } else {
        parts.add(part);
      }
    });
    port.postMessage(request);
  });
}

// Global Settings opens the extension's page, but only for the visitor: a movie or a page can ask for it without a click
const INPUT_COUNTS_MS = 5000;
let lastInput = -Infinity;
for (const type of ['pointerdown', 'pointerup', 'keydown']) {
  window.addEventListener(
    type,
    (e) => {
      if (e.isTrusted) {
        lastInput = performance.now();
      }
    },
    true,
  );
}

answerQuestions(
  {
    async options() {
      if (performance.now() - lastInput > INPUT_COUNTS_MS) {
        throw new Error('only after a click or a key');
      }

      lastInput = -Infinity;
      await tellBackground({ type: 'options' });
    },

    async settings() {
      const { opts } = await chrome.storage.sync.get({ opts: {} });
      return opts as Record<string, unknown>;
    },

    async player() {
      const { script } = await tellBackground<{ script?: string }>({ type: 'player' });
      if (script) {
        await addScript(script);
      }
    },

    asset: ({ name }) => fetchAsset(name),
    module: async ({ name }) => WebAssembly.compile(await fetchAsset(name)),
    page: async ({ hash }) => chrome.runtime.getURL('player.html') + '#' + encodeURIComponent(hash),

    fetch: ({ url, method, headers, body }) =>
      fetchInBackground({
        url,
        method,
        headers,
        body: body ? toBase64(new Uint8Array(body)) : undefined,
        opaque: self.origin === 'null',
      }),
  },
  {
    compile: ({ bytes }) => new WebAssembly.Module(bytes),
    asset: ({ name }) => fetchBytesSync(assetUrl(name)),
  },
);
