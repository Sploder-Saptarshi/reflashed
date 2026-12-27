// The extension's side of the visitor's settings (src/options-page/settings.ts): they are in chrome.storage.sync.
// And the permission to work on web pages.

import { defaultSettings, type Settings, useStore } from '../../src/options-page/settings';

export * from '../../src/options-page/settings';

useStore({
  get: () => chrome.storage.sync.get<Settings>(defaultSettings()),
  save: (changes) => chrome.storage.sync.set(changes),
});

const ALL_SITES = { origins: ['<all_urls>'] };

/** Whether the visitor lets the extension work on web pages. */
export const isAllowedOnSites = () => chrome.permissions.contains(ALL_SITES);
export const askForSites = () => chrome.permissions.request(ALL_SITES);
