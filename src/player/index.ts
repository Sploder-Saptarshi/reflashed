// js/player.js: the player, for reflashed.js (src/element/runtime.ts) and for pages that use it without the element.

import { parse } from '../element/movie/swf-header';
import { FlashSettings } from '../settings';
import { close, isOpen, show } from '../windows/context-menu';
import { start } from './player';

window.ReflashedEngine = { start };
window.FlashSettings = FlashSettings;
window.FlashContextMenu = { show, close, isOpen };
window.SwfSize = { parse };
