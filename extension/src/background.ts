// The background script: puts the content scripts on the pages (none where the visitor switched the extension off),
// adds the player when a page has a movie, sends .swf addresses to the player page, and fetches for movies what the
// page itself may not read.

import {
  errorText,
  FETCH_PORT,
  type FetchPart,
  type FetchRequest,
  type Message,
} from '../../src/takeover/messages';
import { serveFetch } from '../../src/takeover/policy';
import { ACCESS } from './access';
import { CAN_USE_PAGE_WORLD } from './page-world';
import { getSettings, isAllowedOnSites } from './settings';
import { LEAVE_ALONE } from './sites';
import { openSwfAddresses } from './swf-addresses';

const PLAYER_SCRIPT = 'player/js/player.js';

// one change at a time
let changes: Promise<void> = Promise.resolve();
const applySettings = () => (changes = changes.then(applyNow, applyNow));

async function applyNow(): Promise<void> {
  const settings = await getSettings();
  const ids = (await chrome.scripting.getRegisteredContentScripts()).map((script) => script.id);
  if (ids.length) {
    await chrome.scripting.unregisterContentScripts({ ids });
  }

  if (settings.enabled) {
    await registerContentScripts(Object.keys(settings.off));
  }

  await openSwfAddresses(settings.enabled && settings.takeover);
}

async function registerContentScripts(sitesOff: string[]): Promise<void> {
  type Script = chrome.scripting.RegisteredContentScript;
  const base: Partial<Script> = {
    matches: ['<all_urls>'],
    excludeMatches: [...LEAVE_ALONE, ...sitesOff.map((host) => `*://${host}/*`)],
    allFrames: true,
    runAt: 'document_start',
    persistAcrossSessions: true,
  };

  const scripts: Script[] = [
    { ...base, id: 'bridge', js: ['bridge.js'] },
    CAN_USE_PAGE_WORLD
      ? { ...base, id: 'page', js: ['page.js', 'player/reflashed.js'], world: 'MAIN' }
      : { ...base, id: 'page', js: ['legacy.js'] },
  ];

  try {
    // srcdoc and blob: frames too
    await chrome.scripting.registerContentScripts(
      scripts.map((script) => ({ ...script, matchOriginAsFallback: true })),
    );
  } catch {
    // Firefox, Chrome before 119
    await chrome.scripting.registerContentScripts(scripts);
  }
}

chrome.runtime.onInstalled.addListener(async ({ reason }) => {
  await applySettings();
  if (reason === 'install' && !(await isAllowedOnSites())) {
    void chrome.tabs.create({ url: 'options.html#welcome' });
  }
});
chrome.runtime.onStartup.addListener(applySettings);
chrome.permissions.onAdded.addListener(applySettings);
chrome.storage.onChanged.addListener((changed, area) => {
  if (area === 'sync' && (changed.enabled || changed.off || changed.takeover)) {
    void applySettings();
  }
});

// ---- for the content scripts

/** Adds the player to the page that asks, or says which script it has to add itself. */
async function addPlayer(tabId: number, frameId: number): Promise<{ script?: string }> {
  if (!CAN_USE_PAGE_WORLD) {
    return { script: PLAYER_SCRIPT };
  }

  const inject = () =>
    chrome.scripting.executeScript({
      target: { tabId, frameIds: [frameId] },
      world: 'MAIN',
      injectImmediately: true,
      files: [PLAYER_SCRIPT],
    });

  try {
    await inject();
  } catch (e) {
    // Chrome on a busy computer fails now and then to read the file; nothing has run then, so once more
    if (!/Could not load file/.test(errorText(e))) {
      throw e;
    }

    await inject();
  }

  return {};
}

chrome.runtime.onMessage.addListener((message: Message, sender, answer) => {
  if (sender.id !== chrome.runtime.id || !message || !sender.tab) {
    return;
  }

  const reply = (work: Promise<object | void>) => {
    work.then(
      (result) => answer(result ?? {}),
      (e) => answer({ error: errorText(e) }),
    );
    return true; // the answer comes later
  };

  switch (message.type) {
    case 'options':
      return reply(Promise.resolve(chrome.runtime.openOptionsPage()));
    case 'player':
      return reply(addPlayer(sender.tab.id!, sender.frameId!));
  }
});

chrome.runtime.onConnect.addListener((port) => {
  const { sender } = port;
  if (port.name !== FETCH_PORT || sender?.id !== chrome.runtime.id) {
    return;
  }

  const send = (part: FetchPart) => {
    try {
      port.postMessage(part);
    } catch {
      // the page has gone
    }
  };

  port.onMessage.addListener((request: FetchRequest) => {
    serveFetch(request, request.opaque ? { ...sender, origin: 'null' } : sender, send, ACCESS).catch((e) =>
      send({ error: errorText(e) }),
    );
  });
});
