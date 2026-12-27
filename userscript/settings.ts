// The visitor's settings, the same for every site: in the manager's storage. Only the settings page on the site, which
// is ours, changes them: any other page could ask for a change as well as the player in it.

import { defaultSettings, type Settings } from '../src/options-page/settings';
import { type Ask, ASK, type Tell, TELL } from '../src/options-page/settings-events';
import { pageWindow } from './world';

const KEY = 'settings';
export const SETTINGS_PAGE = SITE + 'settings.html';

/** Greasemonkey has none of the functions that answer at once. */
export const canSwitch = typeof GM_getValue === 'function';

function parse(text: unknown): Settings {
  try {
    // only saveSettings() writes it, in the manager's own storage
    return { ...defaultSettings(), ...(JSON.parse(String(text)) as Partial<Settings>) };
  } catch {
    return defaultSettings();
  }
}

/** At once, where the manager can; else the defaults. */
export const settingsNow = () => parse(canSwitch ? GM_getValue!(KEY) : '');

export const readSettings = async () => parse(canSwitch ? GM_getValue!(KEY) : await GM.getValue(KEY));

export async function saveSettings(changes: Partial<Settings>): Promise<Settings> {
  const settings = { ...(await readSettings()), ...changes };
  const text = JSON.stringify(settings);
  await (typeof GM_setValue === 'function' ? GM_setValue(KEY, text) : GM.setValue(KEY, text));
  return settings;
}

export const openSettings = () =>
  typeof GM_openInTab === 'function'
    ? GM_openInTab(SETTINGS_PAGE, false)
    : GM.openInTab(SETTINGS_PAGE, false);

/** Whether this is the settings page, and not in a frame, where another page could lay it under the pointer. */
export const onSettingsPage = () =>
  // Cloudflare Pages sends settings.html on to /settings
  location.href.split(/[?#]/)[0].replace(/\.html$/, '') + '.html' === SETTINGS_PAGE &&
  pageWindow.top === pageWindow.self;

/** Answers the settings page. */
export function serveSettings(): void {
  document.addEventListener(ASK, async (e) => {
    const { id, changes } = JSON.parse((e as CustomEvent<string>).detail) as Ask;
    const settings = changes ? await saveSettings(changes) : await readSettings();
    const tell: Tell = { id, settings, switches: canSwitch };
    document.dispatchEvent(new CustomEvent(TELL, { detail: JSON.stringify(tell) }));
  });
}

/** The manager's menu: the settings, and the switch for this site. */
export function addMenu(): void {
  if (typeof GM_registerMenuCommand !== 'function' || pageWindow.top !== pageWindow.self) {
    return;
  }

  GM_registerMenuCommand('Settings', openSettings);
  const host = location.hostname;
  if (canSwitch && host) {
    const { off } = settingsNow();
    GM_registerMenuCommand(`Switch ${off[host] ? 'on' : 'off'} on ${host}`, async () => {
      const now = { ...(await readSettings()).off };
      if (now[host]) {
        delete now[host];
      } else {
        now[host] = true;
      }

      await saveSettings({ off: now });
      location.reload();
    });
  }
}
