// js/player.js: the player, for reflashed.js (src/element/runtime.ts) and for pages that use it without the element.

import { close, isOpen, show } from '../windows/context-menu';
import { parse } from '../element/swf-header';
import { start } from './player';
import { FlashSettings } from '../settings';

window.ReflashedEngine = { start };
window.FlashSettings = FlashSettings;
window.FlashContextMenu = { show, close, isOpen };
window.SwfSize = { parse };
