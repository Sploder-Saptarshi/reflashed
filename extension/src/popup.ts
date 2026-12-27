// The toolbar button's window: the switches for everything and for this site, and what the page has.

import { animateSwitches, byId } from '../../src/options-page/dom';
import { followTheme } from '../../src/options-page/theme';
import { CAN_USE_PAGE_WORLD } from './page-world';
import { askForSites, getSettings, isAllowedOnSites, saveSettings, setSite } from './settings';

/** A web page's host; '' for anything else. */
function hostOf(address: string | undefined): string {
  try {
    const url = new URL(address ?? '');
    return /^https?:$/.test(url.protocol) ? url.hostname : '';
  } catch {
    return '';
  }
}

interface MovieCount {
  movies: number;
  failed: number;
}

/** The movies in all of a tab's frames; null where the extension is not running. */
async function countMovies(tabId: number): Promise<MovieCount | null> {
  // Firefox before 128 has no scripts in the page's world: through wrappedJSObject
  const world = CAN_USE_PAGE_WORLD ? ({ world: 'MAIN' } as const) : {};
  let total: MovieCount | null = null;
  try {
    const frames = await chrome.scripting.executeScript({
      target: { tabId, allFrames: true },
      ...world,
      // runs in the page: it can use nothing from here
      func: () => {
        const page = (window as { wrappedJSObject?: Window }).wrappedJSObject || window;
        const players = page.Reflashed?.players;
        if (!players) {
          return null;
        }

        const shown = players.filter((player) => player.isConnected);
        return { movies: shown.length, failed: shown.filter((player) => player.state === 'error').length };
      },
    });

    for (const { result } of frames) {
      if (result) {
        total ??= { movies: 0, failed: 0 };
        total.movies += result.movies;
        total.failed += result.failed;
      }
    }
  } catch {
    // the browser's own pages
  }

  return total;
}

function describe(count: MovieCount | null): string {
  if (!count) {
    return 'Not running here. Reload the page if you have just installed the extension.';
  }

  if (!count.movies) {
    return 'No Flash movies on this page.';
  }

  const movies = count.movies === 1 ? 'One Flash movie' : `${count.movies} Flash movies`;
  return `${movies} on this page${count.failed ? `, ${count.failed} could not be loaded` : ''}.`;
}

/** A button that does something elsewhere and closes the window. */
function onClick(id: string, action: () => void): void {
  byId(id).onclick = () => {
    action();
    window.close();
  };
}

async function showPopup(): Promise<void> {
  const [tab] = await chrome.tabs.query({ active: true, currentWindow: true });
  const settings = await getSettings();
  const host = hostOf(tab.url);

  byId('grant').hidden = await isAllowedOnSites();
  onClick('allow', askForSites);

  const everywhere = byId<HTMLInputElement>('on');
  const here = byId<HTMLInputElement>('site');
  const offerReload = () => {
    byId('reload').hidden = !host;
  };

  everywhere.checked = settings.enabled;
  everywhere.onchange = async () => {
    await saveSettings({ enabled: everywhere.checked });
    here.disabled = !host || !everywhere.checked;
    offerReload();
  };

  byId('host').textContent = host || 'not a web page';
  here.checked = !!host && !settings.off[host];
  here.disabled = !host || !settings.enabled;
  here.onchange = async () => {
    await setSite(host, here.checked);
    offerReload();
  };

  animateSwitches();

  onClick('again', () => chrome.tabs.reload(tab.id));
  onClick('open', () => chrome.tabs.create({ url: chrome.runtime.getURL('player.html') }));
  onClick('options', () => chrome.runtime.openOptionsPage());

  const status = byId('status');
  if (!settings.enabled) {
    status.textContent = 'Switched off.';
  } else if (!host) {
    status.textContent = 'This page can’t have Flash movies.';
  } else if (settings.off[host]) {
    status.textContent = 'Switched off on this site.';
  } else {
    status.textContent = describe(await countMovies(tab.id!));
  }
}

followTheme();
void showPopup();
