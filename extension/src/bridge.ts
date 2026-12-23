// The content script in the extension's own world: answers page.ts, which has none of the extension's rights (channel.ts).
// Compiling happens here because a page's Content-Security-Policy may forbid WebAssembly.

import { fromBase64, toBase64 } from '../../src/common/base64';
import {
  type Answer,
  answerEvent,
  HELLO,
  HI,
  type InstantQuestions,
  type PageFetchAnswer,
  type Question,
  questionEvent,
  type Questions,
} from './channel';
import {
  errorText,
  FETCH_PORT,
  type FetchHead,
  type FetchPart,
  type FetchRequest,
  type Message,
} from './messages';

/** Firefox only: gives the page an object it may read. */
declare function cloneInto<T>(value: T, target: Window): T;
const share = <T>(value: T): T => (typeof cloneInto === 'function' ? cloneInto(value, window) : value);

const channel =
  'rf' +
  [...crypto.getRandomValues(new Uint8Array(16))].map((byte) => byte.toString(16).padStart(2, '0')).join('');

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
    const pieces: Uint8Array<ArrayBuffer>[] = [];
    let head: FetchHead | null = null;

    port.onDisconnect.addListener(() => reject(new Error('fetch failed')));
    port.onMessage.addListener(async (part: FetchPart) => {
      if ('error' in part) {
        reject(new Error(part.error));
        port.disconnect();
      } else if ('bytes' in part) {
        pieces.push(fromBase64(part.bytes));
      } else if ('end' in part) {
        port.disconnect();
        resolve({ ...head!, body: await new Blob(pieces).arrayBuffer() });
      } else {
        head = part;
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

const instantAnswers: InstantQuestions = {
  compile: ({ bytes }) => new WebAssembly.Module(bytes),

  asset({ name }) {
    const request = new XMLHttpRequest();
    request.open('GET', assetUrl(name), false);
    // bytes as characters: a synchronous request gives no ArrayBuffer
    request.overrideMimeType('text/plain; charset=x-user-defined');
    request.send();
    return Uint8Array.from(request.responseText, (c) => c.charCodeAt(0));
  },
};

const answers: Questions = {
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
};

const answer = (detail: Answer) =>
  document.dispatchEvent(new CustomEvent(answerEvent(channel), { detail: share(detail) }));

document.addEventListener(questionEvent(channel), async (e) => {
  const question = (e as CustomEvent<Question | null>).detail;
  if (!question) {
    return;
  }

  const { id, op } = question;
  try {
    if (question.instant) {
      // before the first await: page.ts reads the answer as soon as its dispatchEvent() returns
      answer({ id, value: instantAnswers[op as keyof InstantQuestions](question as never) });
    } else {
      answer({ id, value: await answers[op as keyof Questions](question as never) });
    }
  } catch (error) {
    answer({ id, error: errorText(error) });
  }
});

const sayHi = () => document.dispatchEvent(new CustomEvent(HI, { detail: channel }));
document.addEventListener(HELLO, sayHi, { once: true });
sayHi();
