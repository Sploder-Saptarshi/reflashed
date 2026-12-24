// The settings page: the extension's options, and the userscript's page on the site (site/settings.ts).

import { proxyProblem } from '../../src/common/proxy-address';
import { animateSwitches, byId } from './dom';
import { getSettings, saveSettings, setOption, setSite } from './settings';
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

async function listSitesOff(): Promise<void> {
  // the settings page of a userscript whose manager cannot switch it off (site/settings.ts) has no list
  if (!document.getElementById('off')) {
    return;
  }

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

/** What only the extension has: the permission to work on web pages. */
export interface SitesPermission {
  isAllowedOnSites(): Promise<boolean>;
  askForSites(): Promise<boolean>;
}

async function showOptions(permission?: SitesPermission): Promise<void> {
  const settings = await getSettings();
  if (permission) {
    byId('grant').hidden = await permission.isAllowedOnSites();
    byId('allow').onclick = async () => {
      byId('grant').hidden = await permission.askForSites();
    };
  }

  for (const name of ['enabled', 'takeover'] as const) {
    const box = document.querySelector<HTMLInputElement>('#' + name);
    if (!box) {
      continue;
    }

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

  await listSitesOff();
}

/** Fills the page in. `where`: rows for the other of the two are taken out. */
export async function showOptionsPage(
  where: 'extension' | 'userscript',
  permission?: SitesPermission,
): Promise<void> {
  for (const element of document.querySelectorAll<HTMLElement>('[data-only]')) {
    if (element.dataset.only !== where) {
      element.remove();
    }
  }

  // before the settings have come: the page is never seen in the other theme
  themeSwitch(byId<HTMLInputElement>('dark'));
  await showOptions(permission);
}
