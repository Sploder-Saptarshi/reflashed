// js/player.js: the player, for reflashed.js (src/element/runtime.ts) and for pages that use it without the element.
// It puts the player and the Settings panel together.

import { parse } from './common/swf-header';
import { start } from './player/player';
import { FlashSettings } from './settings';
import { close, isOpen, show } from './windows/context-menu';

window.ReflashedEngine = { start: (canvas, options) => start(canvas, options, FlashSettings) };
window.FlashSettings = FlashSettings;
window.FlashContextMenu = { show, close, isOpen };
window.SwfSize = { parse };
