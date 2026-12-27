// The Settings panel, Global Settings and the About box. window.FlashSettings, for the player and for pages.

import type { FlashPlayer, StorageRequest } from '../player/options';
import { openAbout } from './about';
import { askForDevices, askForStorage, openSettings } from './dialogs';
import { openGlobalSettings } from './global-settings';
import { canDisplay, openPanel } from './panel-movie';
import { changePlayerSettings, domainSettings, playerSettings, readRecord, saveRecord } from './record';
import { close, closeFor, isShown, movieUrl, type Owner, Question } from './shown';
import { clear, hostOf, isSecure, limitBytes, privacy, setSessionAnswer, used } from './site';

/** Panel numbers besides those of the tabs. */
const LOCAL_STORAGE = 1;
const SETTINGS_MANAGER = 4;

/** A question whose window is up or loading. */
let current: Question | null = null;

async function open(player: Owner, panel?: number): Promise<void> {
  const opened = player?.startOpts
    ? await openPanel(FlashSettings, player, () => openGlobalSettings(player))
    : 'unavailable';
  if (opened === 'unavailable') {
    openSettings(player, panel === LOCAL_STORAGE ? 'storage' : undefined);
  }
}

/**
 * SettingsManager::ShowSettings: the context menu's Settings... (-1: the tab last shown) and Global Settings... (4),
 * and the movie's Security.showSettings() and System.showSettings().
 */
function show(player: Owner, panel: number): Promise<void> | undefined {
  if (panel === SETTINGS_MANAGER) {
    return openGlobalSettings(player);
  }

  if (panel >= 0) {
    changePlayerSettings({ panel });
  }

  return isShown() ? undefined : open(player, panel);
}

async function ask(player: FlashPlayer, question: Question, openPlainDialog: () => void): Promise<void> {
  current = question;
  const opened = await openPanel(FlashSettings, player, () => {}, question);
  if (opened === 'unavailable') {
    openPlainDialog();
  }
}

/** A SharedObject's flush() needs more room than its site may keep. */
async function requestStorage(player: FlashPlayer, request: StorageRequest): Promise<void> {
  if (current) {
    request.answer(false);
    return;
  }

  const question = new Question('storage', (allow) => {
    current = null;
    request.answer(allow);
  });
  await ask(player, question, () => askForStorage(player, request, question));
}

/**
 * A movie wants the camera or microphone, and its site has no answer yet. The answer is for this session; the panel's
 * "Remember" keeps it. A player too small for the question gets none, and no device.
 */
async function requestPrivacy(player: FlashPlayer, answer: (allow: boolean) => void): Promise<void> {
  if (isShown() || current || !canDisplay(player)) {
    answer(false);
    return;
  }

  const url = movieUrl(player);
  const question = new Question('privacy', (allow) => {
    current = null;
    setSessionAnswer(hostOf(url), isSecure(url), allow);
    answer(allow);
  });
  await ask(player, question, () => askForDevices(player, question));
}

export const FlashSettings = {
  open,
  show,
  openHtml: openSettings,
  about: openAbout,
  close,
  closeFor,
  canDisplay,
  get: readRecord,
  set: saveRecord,
  domain: domainSettings,
  limitBytes,
  privacy,
  playerSetting: (name: string) => playerSettings()[name],
  used,
  clear,
  requestStorage,
  requestPrivacy,
};
