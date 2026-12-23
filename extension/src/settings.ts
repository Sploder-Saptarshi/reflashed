// The visitor's settings, in chrome.storage.sync: shared by the background script and the extension's pages.

export interface Settings {
  /** false: the extension does nothing. */
  enabled: boolean;
  /** Open .swf addresses in the extension's own page. */
  takeover: boolean;
  /** Sites it leaves alone, by host name. */
  off: Record<string, true>;
  /** Player options (docs/API.md) the visitor changed; they win over what a page asks for. */
  opts: Record<string, unknown>;
}

const DEFAULTS: Settings = { enabled: true, takeover: true, off: {}, opts: {} };

export const getSettings = () => chrome.storage.sync.get(DEFAULTS) as Promise<Settings>;
export const saveSettings = (changes: Partial<Settings>) => chrome.storage.sync.set(changes);

export async function setSite(host: string, on: boolean): Promise<void> {
  const off = { ...(await getSettings()).off };
  if (on) {
    delete off[host];
  } else {
    off[host] = true;
  }

  await saveSettings({ off });
}

/** Without a value the option is the page's to decide again. */
export async function setOption(name: string, value: unknown): Promise<void> {
  const opts = { ...(await getSettings()).opts };
  if (value === undefined || value === null || value === '') {
    delete opts[name];
  } else {
    opts[name] = value;
  }

  await saveSettings({ opts });
}

const ALL_SITES = { origins: ['<all_urls>'] };

/** Whether the visitor lets the extension work on web pages. */
export const isAllowedOnSites = () => chrome.permissions.contains(ALL_SITES);
export const askForSites = () => chrome.permissions.request(ALL_SITES);
