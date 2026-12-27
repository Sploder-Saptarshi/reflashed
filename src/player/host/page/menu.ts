// The movie's part of the context menu: which built-in items it leaves, and its own (platform/page/context_menu.c).

import type { HostContext } from '../context';

export interface MenuItem {
  /** For the 'item' command. */
  index: number;
  caption: string;
  /** A line above it. */
  separator: boolean;
  enabled: boolean;
}

export interface Menu {
  /** Bits: save, zoom, quality, play, loop, rewind, forward and back, print. */
  builtins: number;
  items: MenuItem[];
  /** Bits of the commands for the text under the mouse (text_keys.c, reflashed_edit_items). */
  edit: number;
}

const ALL_BUILTINS = 0xff;
const MAX_ITEMS = 15;
const MAX_CAPTION = 100;

// an item's flags
const HAS_SEPARATOR = 1;
const IS_ENABLED = 2;
const IS_VISIBLE = 4;

/** Commands of the player's own menus, whose names a movie's items may not have. */
const COMMANDS = [
  'save',
  'zoom in',
  'zoom out',
  '100%',
  'show all',
  'quality',
  'play',
  'loop',
  'rewind',
  'forward',
  'back',
  'movie not loaded',
  'settings',
  'about',
  'print',
  'show redraw regions',
  'debugger',
  'undo',
  'cut',
  'copy',
  'paste',
  'delete',
  'select all',
  'open',
  'open in new window',
  'copy link location',
];

/** Those that count in every version of SWF. */
const REFUSED = new Set([
  ...COMMANDS.filter((name) => !['save', 'undo', 'about'].includes(name)),
  'global settings',
]);

/** Up to SWF 10 the beginning of a command's name ("Zoom") is refused too. */
const LAST_STRICT_VERSION = 10;

/**
 * A movie's caption as Flash Player 32 shows it (CorePlayer::ProcessCaption), or null when it drops the item: without
 * text, one of the player's commands, one that names the player, or the same as an earlier one. '&' marks an access
 * key.
 */
function processCaption(text: string, earlier: Set<string>, swfVersion: number): string | null {
  const caption = text.replace(/^[\0-\x20\x7f]+|[\0-\x20\x7f]+$/g, '').slice(0, MAX_CAPTION);
  const plain = caption.replace(/&/g, '');
  const name = plain.toLowerCase();

  const isBeginningOfCommand =
    COMMANDS.some((command) => command.startsWith(name)) || /^(print|settings)\./.test(name);

  if (
    !plain ||
    earlier.has(plain) ||
    REFUSED.has(name.replace(/\.+$/, '')) ||
    (swfVersion <= LAST_STRICT_VERSION && isBeginningOfCommand) ||
    /macromedia|flash player|settings|adobe/.test(name)
  ) {
    return null;
  }

  earlier.add(plain);
  return caption.replace(/&(.?)/g, '$1');
}

/**
 * The menu for the object under the mouse; null when the movie takes the right button itself. The player writes it as
 * lines: "?<built-ins> <SWF version>", then "<index>\t<flags>\t<caption>" for each item.
 */
export function readMenu({ memory }: HostContext): Menu | null {
  const { exports } = memory;
  if (!exports.reflashed_ctxmenu_wanted()) {
    return null;
  }

  const text = exports.reflashed_ctxmenu_items();
  const menu: Menu = { builtins: ALL_BUILTINS, items: [], edit: exports.reflashed_ctxmenu_edit() };
  if (!text) {
    return menu;
  }

  const [head, ...lines] = memory.string(text).split('\n');
  const [builtins, swfVersion] = head.slice(1).split(' ').map(Number);
  const captions = new Set<string>();

  menu.builtins = builtins;
  for (const line of lines) {
    if (!line || captions.size === MAX_ITEMS) {
      continue;
    }

    const [index, flagsText, captionText] = line.split('\t');
    const caption = processCaption(captionText, captions, swfVersion);
    const flags = Number(flagsText);

    // an invisible item's caption counts too
    if (caption !== null && flags & IS_VISIBLE) {
      menu.items.push({
        index: Number(index),
        caption,
        separator: !!(flags & HAS_SEPARATOR),
        enabled: !!(flags & IS_ENABLED),
      });
    }
  }

  return menu;
}
