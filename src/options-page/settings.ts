// The visitor's settings, shared by the background script, the extension's pages and the userscript's settings page
// (site/settings.ts). Who uses them says where they are kept: extension/src/settings.ts, site/settings.ts.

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

export const defaultSettings = (): Settings => structuredClone(DEFAULTS);

/** Where they are kept. */
export interface SettingsStore {
  get(): Promise<Settings>;
  save(changes: Partial<Settings>): Promise<unknown>;
}

let store: SettingsStore;

export function useStore(where: SettingsStore): void {
  store = where;
}

export const getSettings = () => store.get();
export const saveSettings = (changes: Partial<Settings>) => store.save(changes);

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
