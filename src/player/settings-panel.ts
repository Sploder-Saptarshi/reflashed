// What the player asks of the Settings panel (src/settings), which the player's script hands to start()
// (src/engine.ts): the panel plays a movie itself, so the player does not import it.

import type { FlashPlayer, PrivacyAnswer, StorageRequest } from './options';

export interface SettingsPanel {
  /** One of the settings that hold for all movies. */
  playerSetting(name: string): unknown;
  /** The room in bytes for the SharedObjects of a movie's site. */
  limitBytes(url?: string): number;
  privacy(url?: string): PrivacyAnswer;
  requestStorage(player: FlashPlayer, request: StorageRequest): unknown;
  requestPrivacy(player: FlashPlayer, answer: (allow: boolean) => void): unknown;
  show(player: FlashPlayer, panel: number): unknown;
  canDisplay(player: FlashPlayer): boolean;
  about(player: FlashPlayer): unknown;
  closeFor(player: FlashPlayer): void;
}
