// How the rules for movies' loads (src/takeover/policy.ts) reach the web in the extension.

import type { Access } from '../../src/takeover/policy';

export const ACCESS: Access = {
  fetch: (url, init) => fetch(url, init),
  movieSites: async (document) => {
    const stored = await chrome.storage.session.get({ [document]: [] });
    return stored[document] as string[];
  },
  setMovieSites: (document, sites) => chrome.storage.session.set({ [document]: sites }),
};
