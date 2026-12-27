// Global Settings. Adobe's was a page of its site, gone now, that set Flash Player up for every site. The browser
// extension has a settings page for that (option `globalSettings` opens it). A site that brings the player itself gets
// this window instead, for all movies of the site: a page can keep nothing for other sites. Its last tab is Adobe's
// Website Storage and Website Privacy panels.

import { proxyProblem } from '../common/proxy-address';
import { build, confirmTwice, fillSelect, initTabs } from '../windows/controls';
import { canSave, changeDomainSettings, changeOption, readRecord } from './record';
import { close, isShown, type Owner, showDialog, tellPrivacyChanged } from './shown';
import { forgetSessionAnswers, forgetSite, formatBytes, knownSites, rememberedAnswer, used } from './site';
import { sum } from '../common/sum';

const WIDTH = 430;

interface Choice {
  /** The player's option (docs/API.md). */
  option:
    | 'autoplay'
    | 'showLoading'
    | 'volume'
    | 'quality'
    | 'hwVideo'
    | 'storage'
    | 'camera'
    | 'openUrl'
    | 'windowColor'
    | 'siteWindowColor';
  label: string;
  /** A value of undefined: the page decides. */
  values: [value: unknown, label: string][];
}

const SITES_CHOICE: [undefined, string] = [undefined, 'as the site asks'];

const PLAYING: Choice[] = [
  {
    option: 'autoplay',
    label: 'Start movies',
    values: [
      SITES_CHOICE,
      ['on', 'at once'],
      ['auto', 'at once when sound may play'],
      ['off', 'when I click'],
    ],
  },
  {
    option: 'showLoading',
    label: 'Loading screen',
    values: [SITES_CHOICE, [true, 'show'], [false, 'hide']],
  },
  {
    option: 'volume',
    label: 'Sound volume',
    values: [SITES_CHOICE, [1, '100%'], [0.75, '75%'], [0.5, '50%'], [0.25, '25%'], [0, 'silent']],
  },
  {
    option: 'quality',
    label: 'Quality',
    values: [SITES_CHOICE, ['low', 'low'], ['medium', 'medium'], ['high', 'high'], ['best', 'best']],
  },
  {
    option: 'hwVideo',
    label: 'Hardware video decoding',
    values: [
      [undefined, 'on'],
      [false, 'off'],
    ],
  },
];

const LOOKS: Choice[] = [
  {
    option: 'windowColor',
    label: 'Window color',
    values: [
      SITES_CHOICE,
      ['#74b8fc', 'Sky (Windows 7)'],
      ['#0046ad', 'Twilight'],
      ['#32cdcd', 'Sea'],
      ['#14a600', 'Leaf'],
      ['#97d937', 'Lime'],
      ['#fadc0e', 'Sun'],
      ['#ff9c00', 'Pumpkin'],
      ['#ce0f0f', 'Ruby'],
      ['#ff0099', 'Fuchsia'],
      ['#fcc7f8', 'Blush'],
      ['#6e3ba1', 'Violet'],
      ['#8d5a94', 'Lavender'],
      ['#98844c', 'Taupe'],
      ['#4f1b1b', 'Chocolate'],
      ['#555555', 'Slate'],
      ['#fcfcfc', 'Frost'],
    ],
  },
  {
    option: 'siteWindowColor',
    label: 'When the site has its own',
    values: [
      [undefined, 'keep the site’s'],
      [false, 'use mine'],
    ],
  },
];

const PRIVACY: Choice[] = [
  {
    option: 'storage',
    label: 'Storing data on this computer',
    values: [SITES_CHOICE, ['ask', 'ask above 100 KB'], ['allow', 'always allow'], ['deny', 'never']],
  },
  {
    option: 'camera',
    label: 'Camera and microphone',
    values: [SITES_CHOICE, ['ask', 'ask'], ['deny', 'never']],
  },
  {
    option: 'openUrl',
    label: 'Links that movies open',
    values: [SITES_CHOICE, ['confirm', 'ask first'], ['deny', 'never open']],
  },
];

const choiceRow = ({ option, label }: Choice) => `<div class="field-row choice">
<label for="fs-g-${option}">${label}</label><select id="fs-g-${option}" data-opt="${option}"></select>
</div>`;

const CONTENT = `<menu role="tablist" aria-label="Global Settings">
<button role="tab" aria-controls="fs-g1">Playing</button>
<button role="tab" aria-controls="fs-g2">Looks</button>
<button role="tab" aria-controls="fs-g3">Privacy</button>
<button role="tab" aria-controls="fs-g4">Stored Data</button>
</menu>
<div class="panels">
<article role="tabpanel" id="fs-g1">${PLAYING.map(choiceRow).join('')}</article>
<article role="tabpanel" id="fs-g2" hidden>${LOOKS.map(choiceRow).join('')}</article>
<article role="tabpanel" id="fs-g3" hidden>${PRIVACY.map(choiceRow).join('')}<div class="field-row choice">
<label for="fs-g-socketProxy">Socket proxy</label>
<input type="text" id="fs-g-socketProxy" data-opt="socketProxy" placeholder="as the site asks" spellcheck="false">
</div></article>
<article role="tabpanel" id="fs-g4" hidden>
<div class="fs-sites"></div>
<div class="total"><span class="fs-all"></span><button type="button" class="fs-delall">Delete all</button></div>
</article>
</div>
<section class="footer"><span class="fs-note"></span><button type="button" class="fs-ok">Close</button></section>`;

const SITE = `<b></b><span></span><select title="Camera and microphone" aria-label="Camera and microphone">
<option value="ask">camera: ask</option>
<option value="allow">camera: allow</option>
<option value="deny">camera: deny</option>
</select><button type="button">Delete</button>`;

function buildSite(host: string, onPrivacy: () => void, onDelete: () => void): HTMLElement {
  const row = build(SITE, 'fs-site');
  const [name, size] = row.children as unknown as HTMLElement[];
  const camera = row.querySelector('select')!;

  name.textContent = name.title = host;
  size.textContent = formatBytes(used(host)[0]);

  const forHttps = rememberedAnswer(host, true);
  camera.value = forHttps === 'ask' ? rememberedAnswer(host, false) : forHttps;
  camera.addEventListener('change', () => {
    const always = camera.value !== 'ask';
    const allow = camera.value === 'allow';
    changeDomainSettings(host, { always, alwaysSecure: always, allow, allowSecure: allow });
    forgetSessionAnswers(host);
    onPrivacy();
  });

  confirmTwice(row.querySelector('button')!, onDelete);
  return row;
}

function openWindow(player: Owner): void {
  const content = build(CONTENT, 'global-settings');
  const find = <T extends HTMLElement>(selector: string) => content.querySelector<T>(selector)!;
  const closeButton = find('.fs-ok');
  const deleteAll = find<HTMLButtonElement>('.fs-delall');

  find('.fs-note').textContent = canSave()
    ? `For all Flash movies on ${location.hostname || 'this page'}, from the next time its page loads.`
    : 'The browser does not let this page keep settings.';

  const { opts: saved = {} } = readRecord();
  for (const { option, values } of [...PLAYING, ...LOOKS, ...PRIVACY]) {
    fillSelect(
      find(`[data-opt=${option}]`),
      values.map(([, label]) => label),
      Math.max(
        0,
        values.findIndex(([value]) => value === saved[option]),
      ),
      (index) => changeOption(option, values[index][0]),
    );
  }

  const proxy = find<HTMLInputElement>('[data-opt=socketProxy]');
  proxy.value = String(saved.socketProxy ?? '');
  proxy.addEventListener('change', () => {
    const address = proxy.value.trim();
    const problem = address ? proxyProblem(address) : '';
    proxy.setCustomValidity(problem);
    proxy.reportValidity();
    if (!problem) {
      changeOption('socketProxy', address || undefined);
    }
  });

  const onPrivacy = () => tellPrivacyChanged(player);

  const showSites = () => {
    const hosts = knownSites();
    const total = sum(hosts.map((host) => used(host)[0]));

    find('.fs-sites').replaceChildren(
      ...hosts.map((host) => buildSite(host, onPrivacy, () => deleteSites([host]))),
    );
    if (!hosts.length) {
      find('.fs-sites').append(build('No movie has stored anything here.', 'empty'));
    }

    find('.fs-all').textContent = `${formatBytes(total)} in all`;
    deleteAll.disabled = !hosts.length;
  };

  // these are saved games: a second click confirms it
  const deleteSites = (hosts: string[]) => {
    hosts.forEach(forgetSite);
    onPrivacy();
    showSites();
    closeButton.focus();
  };

  confirmTwice(deleteAll, () => deleteSites(knownSites()));
  showSites();
  closeButton.addEventListener('click', close);
  initTabs(content);
  showDialog(player, {
    title: 'Reflashed Global Settings',
    content,
    width: Math.min(WIDTH, innerWidth - 8),
  });
}

export async function openGlobalSettings(player: Owner): Promise<void> {
  const own = player?.startOpts?.globalSettings;
  if (own) {
    try {
      await own();
    } catch (e) {
      console.info('Global Settings:', e);
    }

    return;
  }

  if (isShown()) {
    return;
  }

  if (document.fullscreenElement) {
    try {
      await document.exitFullscreen();
    } catch {
      return;
    }
  }

  openWindow(player);
}
