// Chrome 95 to 111, first in the background page, the extension's pages and the content scripts of the package for old
// Chrome (a version 2 manifest: these versions let a version 3 extension run no WebAssembly of its own, or have no
// scripts for the page's world). Gives them the calls the other files use: promises, chrome.scripting,
// chrome.storage.session.

import { getSettings, type Settings } from './settings';

type Callback = (...args: unknown[]) => void;

/** Makes functions that take a callback return a promise. */
function promisify(api: object | undefined, ...names: string[]): void {
  // old browsers lack some of the APIs, and some functions of others
  const members = api as Record<string, unknown> | undefined;
  for (const name of names) {
    const member = members?.[name];
    if (typeof member === 'function') {
      const original = member.bind(api) as Callback;
      members![name] = (...args: unknown[]) =>
        new Promise((resolve, reject) => {
          original(...args, (result: unknown) => {
            const error = chrome.runtime.lastError;
            if (error) {
              reject(new Error(error.message));
            } else {
              resolve(result);
            }
          });
        });
    }
  }
}

/** chrome.storage.session: gone with the background page, as the real one is with the browser. */
function sessionStorageArea() {
  const stored: Record<string, unknown> = {};
  return {
    async get(defaults: Record<string, unknown>) {
      const known = Object.keys(defaults).filter((key) => key in stored);
      return { ...defaults, ...Object.fromEntries(known.map((key) => [key, stored[key]])) };
    },
    async set(values: Record<string, unknown>) {
      Object.assign(stored, values);
    },
  };
}

/** chrome.scripting, with its scripts already in the manifest. */
const scripting = {
  getRegisteredContentScripts: async () => [],
  unregisterContentScripts: async () => {},
  registerContentScripts: async () => {},

  /** Runs `func` in the page's own world: an element with its text, which leaves the result in an attribute. */
  async executeScript({ target, func }: { target: { tabId: number }; func: () => unknown }) {
    const inPage = `document.currentScript.dataset.r = JSON.stringify((${func})())`;
    const code = `(() => {
      const script = document.createElement('script');
      script.textContent = ${JSON.stringify(inPage)};
      document.documentElement.append(script);
      script.remove();
      return JSON.parse(script.dataset.r || 'null');
    })()`;
    // promisify() below made it return a promise, of one result for each frame
    const results = (await chrome.tabs.executeScript(target.tabId, { allFrames: true, code })) as unknown[];
    return results.map((result) => ({ result }));
  },
};

/**
 * Manifest scripts run on every page. legacy.ts asks for page.js at once, with its site: refused where the extension is
 * off. storage.sync answers later than the first pages ask, so the answer is kept in localStorage too.
 */
function refusePagesSwitchedOff(): void {
  // only update() below writes it
  let state = JSON.parse(localStorage.getItem('off') || '{"enabled":true,"off":{}}') as Pick<
    Settings,
    'enabled' | 'off'
  >;

  const update = async () => {
    const { enabled, off } = await getSettings();
    state = { enabled, off };
    localStorage.off = JSON.stringify(state);
  };

  chrome.webRequest.onBeforeRequest.addListener(
    ({ url }) => {
      const site = decodeURIComponent(url.split('?')[1] || '');
      return { cancel: !state.enabled || !!state.off[site] };
    },
    { urls: [chrome.runtime.getURL('page.js') + '*'] },
    ['blocking'],
  );
  chrome.storage.onChanged.addListener(update);
  void update();
}

promisify(chrome.storage?.sync, 'get', 'set', 'remove');
promisify(chrome.runtime, 'sendMessage', 'openOptionsPage');
promisify(chrome.permissions, 'contains', 'request');
promisify(chrome.tabs, 'query', 'create', 'executeScript');
promisify(chrome.declarativeNetRequest, 'updateDynamicRules');

const isContentScript = !chrome.tabs;
if (!isContentScript) {
  Object.defineProperty(chrome.storage, 'session', { configurable: true, value: sessionStorageArea() });
  Object.assign(chrome, { scripting });

  if (chrome.webRequest && location.pathname === '/_generated_background_page.html') {
    refusePagesSwitchedOff();
  }
}
