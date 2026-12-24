// The extension's options page.

import { animateSwitches, byId } from './dom';
import { askForSites, getSettings, isAllowedOnSites, saveSettings, setOption, setSite } from './settings';
import { themeSwitch } from './theme';

/** A field's text as an option: '' (as the site asks), true, false, a number or a text. */
function parseOption(text: string): unknown {
  if (text === '') {
    return undefined;
  }

  if (text === 'true' || text === 'false') {
    return text === 'true';
  }

  return /^[\d.]+$/.test(text) ? +text : text;
}

/** What is wrong with a socket proxy's address, or ''. */
function proxyProblem(address: string): string {
  try {
    const { protocol } = new URL(address.replace(/[{}]/g, ''));
    return /^wss?:$/.test(protocol) ? '' : 'The address starts with ws:// or wss://';
  } catch {
    return 'This is not an address';
  }
}

async function listSitesOff(): Promise<void> {
  const hosts = Object.keys((await getSettings()).off).sort();
  byId('none').hidden = hosts.length > 0;
  byId('off').replaceChildren(
    ...hosts.map((host) => {
      const row = document.createElement('div');
      const name = document.createElement('span');
      const button = document.createElement('button');

      row.className = 'row';
      name.textContent = host;
      button.textContent = 'Switch on';
      button.onclick = async () => {
        await setSite(host, true);
        void listSitesOff();
      };
      row.append(name, button);
      return row;
    }),
  );
}

async function showOptions(): Promise<void> {
  const settings = await getSettings();
  byId('grant').hidden = await isAllowedOnSites();
  byId('allow').onclick = async () => {
    byId('grant').hidden = await askForSites();
  };

  for (const name of ['enabled', 'takeover'] as const) {
    const box = byId<HTMLInputElement>(name);
    box.checked = settings[name];
    box.onchange = () => saveSettings({ [name]: box.checked });
  }

  animateSwitches();

  for (const field of document.querySelectorAll<HTMLInputElement | HTMLSelectElement>('[data-opt]')) {
    const name = field.dataset.opt!;
    field.value = String(settings.opts[name] ?? '');
    field.onchange = () => {
      const text = field.value.trim();
      const problem = name === 'socketProxy' && text ? proxyProblem(text) : '';
      field.setCustomValidity(problem);
      field.reportValidity();
      if (!problem) {
        void setOption(name, parseOption(text));
      }
    };
  }

  void listSitesOff();
  chrome.storage.onChanged.addListener((changed) => {
    if (changed.off) {
      void listSitesOff();
    }
  });
}

// before the settings have come: the page is never seen in the other theme
themeSwitch(byId<HTMLInputElement>('dark'));
void showOptions();
