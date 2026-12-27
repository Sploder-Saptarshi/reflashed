// Flash Player's own Settings panel: the settings movie that is built into Flash Player 35 (native/avm1/movies/
// copies it: Adobe's data, which is not in the repository), played by a second player over the first as
// SettingsManager::ShowSettings shows it, a modal layer: the movie behind gets no input until it closes.
//
// The page has SettingsManager's part here (HandleSettingsDialog). It gives the settings it keeps to the movie, and
// gets them back whenever one changes, as addresses that the movie opens:
// http://reflashed-settings.invalid/<answer>?ps_...&ds_... where the answer is 'ok' (the Close button), 'allow',
// 'klimit' and the like, ps_ a player's setting, ds_ a site's.

import { Cleanup } from '../common/cleanup';
import { CAMERA, MICROPHONE } from '../player/capture/devices';
import type { FlashPlayer, PlayerOptions } from '../player/options';
import { start } from '../player/player';
import type { SettingsPanel } from '../player/settings-panel';
import { WINDOW_ID } from '../windows/ids';
import { layer } from '../windows/layer';
import { createDeviceNote } from './device-note';
import {
  changeDomainSettings,
  changePlayerSettings,
  type DomainSettings,
  domainSettings,
  Limit,
  type PlayerSettings,
  playerSettings,
} from './record';
import { close, isShown, movieUrl, type Question, show, tellPrivacyChanged } from './shown';
import { hostOf, isSecure, setSessionAnswer, used } from './site';

const FILE = 'settings.swf';
const WIDTH = 215;
const HEIGHT = 138;

/** Tabs whose devices the panel shows at work. */
const DEVICE_TABS: Record<number, typeof CAMERA | typeof MICROPHONE> = { 2: MICROPHONE, 3: CAMERA };

/** Where in the panel a click tries the device. */
const DEVICE_AREA = { top: 34, bottom: 104 };

/** What the settings movie shows (its inputState.Mode). */
const Mode = { Settings: 0, StorageQuestion: 1, PrivacyQuestion: 2 } as const;

const NUMBERS = ['panel', 'gain', 'klimit'];
const SWITCHES = ['echosuppression', 'safefullscreen', 'allow', 'allowSecure', 'always', 'alwaysSecure'];
const DEVICE_SETTINGS = ['defaultCamera', 'defaultMicrophone', 'gain', 'echosuppression'];

const ANSWER = /^http:\/\/reflashed-settings\.invalid\/([^?]*)\??(.*)$/;

const POINTER_EVENTS = [
  'pointerdown',
  'pointerup',
  'pointermove',
  'mousedown',
  'mouseup',
  'mousemove',
  'click',
  'dblclick',
  'wheel',
  'touchstart',
  'touchend',
];
const KEY_EVENTS = ['keydown', 'keyup', 'keypress'];

const files = new Map<string, Promise<ArrayBuffer | null>>();

const settingsUrl = (player: FlashPlayer) => new URL(FILE, player.startOpts?.assets || location.href).href;

/** null when this copy of the player has no settings movie. */
function loadMovie(player: FlashPlayer): Promise<ArrayBuffer | null> {
  const url = settingsUrl(player);
  let file = files.get(url);
  if (!file) {
    const load = async () => {
      const { asset } = player.startOpts;
      if (asset) {
        return asset(FILE);
      }

      const response = await fetch(url);
      return response.ok ? response.arrayBuffer() : null;
    };

    file = load().catch(() => null);
    files.set(url, file);
  }

  return file;
}

/** The panel opens only where the player's area holds it whole (SettingsManager::CanDisplay). */
export function canDisplay(player: FlashPlayer): boolean {
  const { offsetWidth: width, offsetHeight: height } = player.canvas;
  return width >= WIDTH && height >= HEIGHT;
}

interface Answer {
  /** 'ok', 'allow', ... */
  action: string;
  player: PlayerSettings;
  domain: DomainSettings;
}

function parseValue(name: string, value: string): unknown {
  if (NUMBERS.includes(name)) {
    return Number(value);
  }

  return SWITCHES.includes(name) ? value === 'true' : value;
}

function parseAnswer(url: string): Answer | null {
  const match = ANSWER.exec(url);
  if (!match) {
    return null;
  }

  const answer: Answer = { action: decodeURIComponent(match[1]), player: {}, domain: {} };
  for (const [key, value] of new URLSearchParams(match[2])) {
    const name = key.slice(3);
    if (value === '' || value === 'undefined') {
      continue;
    }

    if (key.startsWith('ps_')) {
      answer.player[name] = parseValue(name, value);
    } else if (key.startsWith('ds_')) {
      answer.domain[name] = parseValue(name, value);
    }
  }

  return answer;
}

/** The settings as the movie's variables. */
function movieVariables(player: FlashPlayer, usedBytes: number, question?: Question): string {
  const url = movieUrl(player);
  const mode = { storage: Mode.StorageQuestion, privacy: Mode.PrivacyQuestion };
  const variables: Record<string, unknown> = {
    is_Mode: question ? mode[question.kind] : Mode.Settings,
    is_domain: hostOf(url),
    is_url: url,
    is_secure: isSecure(url),
    is_kcurrent: Math.ceil(usedBytes / 1024),
    // the one in use when none was chosen
    is_mic: player.host?.capture.microphoneName() ?? '',
  };

  const addAll = (prefix: string, settings: object) =>
    Object.entries(settings).forEach(([name, value]) => {
      variables[prefix + name] = value;
    });

  addAll('ps_', playerSettings());
  addAll('ds_', domainSettings(hostOf(url)));
  return new URLSearchParams(variables as Record<string, string>).toString();
}

/** The elements over the movie's canvas. They follow its size, and show nothing until setVisible(). */
function createPanel(player: FlashPlayer, note: HTMLElement, cleanup: Cleanup) {
  const { canvas: movieCanvas } = player;
  const parent = movieCanvas.parentElement!;
  const scale = player.dpr || window.devicePixelRatio || 1;
  const snap = (size: number) => Math.round(size * scale) / scale;

  const cover = document.createElement('div');
  const panel = document.createElement('div');
  const shadow = document.createElement('div');
  const canvas = document.createElement('canvas');

  cover.id = WINDOW_ID;
  cover.className = 'settings-panel';
  cover.style.opacity = '0';
  panel.className = 'panel';
  shadow.className = 'shadow';
  canvas.tabIndex = 0;
  panel.append(shadow, canvas, note);
  cover.append(panel);

  if (getComputedStyle(parent).position === 'static') {
    parent.style.position = 'relative';
  }

  // in the middle at its own size, whatever the movie's scale mode (SettingsManager::DoLayout), on whole pixels
  const place = () => {
    // not getBoundingClientRect(): the page may have scaled the player, and the cover with it
    const { offsetWidth: width, offsetHeight: height } = movieCanvas;
    Object.assign(cover.style, {
      left: movieCanvas.offsetLeft + 'px',
      top: movieCanvas.offsetTop + 'px',
      width: width + 'px',
      height: height + 'px',
    });
    panel.style.left = snap(Math.floor((width - WIDTH) / 2)) + 'px';
    panel.style.top = snap(Math.floor((height - HEIGHT) / 2)) + 'px';
  };

  place();
  const observer = new ResizeObserver(place);
  observer.observe(movieCanvas);
  cleanup.add(() => observer.disconnect());

  // clicks and keys stay with the panel
  cover.addEventListener('contextmenu', (e) => e.preventDefault());
  for (const type of POINTER_EVENTS) {
    const onEvent = (e: Event) => {
      e.stopPropagation();
      if (e.target !== canvas && (type === 'pointerdown' || type === 'mousedown')) {
        e.preventDefault();
        canvas.focus();
      }
    };

    cover.addEventListener(type, onEvent, { passive: false });
  }

  for (const type of KEY_EVENTS) {
    cover.addEventListener(type, (e) => e.stopPropagation());
  }

  layer(cover, parent);
  cleanup.add(() => cover.remove());

  return {
    canvas,
    size: (): [number, number] => [snap(WIDTH), snap(HEIGHT)],
    setVisible: () => {
      cover.style.opacity = '1';
    },
  };
}

/**
 * Shows the panel, or a question in it. 'unavailable' when there is no settings movie; 'too small': nothing opens, as
 * in Flash Player.
 */
export async function openPanel(
  settings: SettingsPanel,
  player: FlashPlayer,
  onHelp: () => void,
  question?: Question,
): Promise<'opened' | 'too small' | 'unavailable'> {
  const swf = await loadMovie(player);
  if (!swf) {
    return 'unavailable';
  }

  if (!canDisplay(player)) {
    question?.answer(false);
    return 'too small';
  }

  if (player.stopped) {
    question?.answer(false);
    return 'opened';
  }

  close();

  const url = movieUrl(player);
  const host = hostOf(url);
  const secure = isSecure(url);
  const cleanup = new Cleanup();
  let panelPlayer: FlashPlayer | null = null;
  let tab = playerSettings().panel ?? -1;

  const note = createDeviceNote(() => {
    const kind = DEVICE_TABS[tab];
    const capture = panelPlayer?.host.capture;
    return !question && kind && capture ? { kind, capture } : null;
  });
  const panel = createPanel(player, note.element, cleanup);

  panel.canvas.addEventListener('click', (e) => {
    if (e.offsetY > DEVICE_AREA.top && e.offsetY < DEVICE_AREA.bottom) {
      note.request();
    }
  });

  const window = {
    player,
    question,
    close: () => {
      note.close();
      cleanup.run();
      panelPlayer?.stop();
      player.canvas.focus();
    },
  };

  show(window);

  /** Bytes the site's data takes; `purge`: when that is more than its new limit, the data is deleted. */
  const usage = (purge: boolean): number => {
    try {
      return player.host.commands.run('storage', purge ? 1 : 0);
    } catch {
      return used(host)[0];
    }
  };

  const onAnswer = (answer: Answer) => {
    const { action } = answer;

    // the button showed a page of Adobe's site, gone now; not while a movie waits for an answer
    if (action === 'help') {
      if (!question) {
        close();
        onHelp();
      }

      return;
    }

    tab = answer.player.panel ?? tab;
    if (!question) {
      changePlayerSettings(answer.player);
      if (DEVICE_SETTINGS.includes(action)) {
        // the movie's devices, and the tab's own
        player.host.capture.settingChanged(action);
        panelPlayer?.host.capture.settingChanged(action);
      }
    }

    // the movie has its tab ready at its first answer: the panel appears whole, as Flash Player's
    panel.setVisible();

    if (question?.kind === 'privacy') {
      if (['1', '0', '-1'].includes(action)) {
        question.answer(action === '1');
        close();
      }

      return;
    }

    changeDomainSettings(host, answer.domain);
    switch (action) {
      case 'ok':
        // Allow has made it so
        question?.answer(answer.domain.klimit === Limit.Unlimited);
        close();
        break;

      case 'allow':
        setSessionAnswer(host, secure, !!(secure ? answer.domain.allowSecure : answer.domain.allow));
        tellPrivacyChanged(player);
        break;

      case 'always':
        tellPrivacyChanged(player);
        break;

      case 'klimit':
        usage(true);
    }
  };

  try {
    const options: PlayerOptions = {
      ...player.startOpts,
      player: undefined,
      swf: new Uint8Array(swf),
      swfAgain: null,
      swfUrl: settingsUrl(player),
      appSandbox: true,
      name: FILE,
      store: null,
      size: panel.size,
      flashVars: movieVariables(player, usage(false), question),
      eiTarget: {},
      objectId: '',
      keys: panel.canvas,
      menu: false,
      privacy: () => 'allow',
      capturePrompt: (kind) => kind === CAMERA,
      openURL: (address) => {
        const answer = parseAnswer(address);
        if (answer && isShown(window)) {
          onAnswer(answer);
        }
      },
      allowScriptAccess: 'always',
      allowNetworking: 'all',
      log: () => {},
      onError: close,
    };
    // the panel's own player asks this panel for the visitor's choices too
    const started = await start(panel.canvas, options, settings);

    if (isShown(window)) {
      panelPlayer = started;
      panel.canvas.focus();
    } else {
      started.stop();
    }
  } catch {
    // the question goes to the plain dialog
    window.question = undefined;
    if (isShown(window)) {
      close();
    }

    return 'unavailable';
  }

  return 'opened';
}
