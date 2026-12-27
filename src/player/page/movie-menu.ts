// Flash Player's context menu over the movie: the movie's own items, the built-in ones that its ContextMenu leaves on,
// then Settings and About. src/windows/context-menu.ts draws it; most commands run in the player
// (platform/page/player_commands.c, reflashed_player_cmd).

import * as contextMenu from '../../windows/context-menu';
import type { FlashHost, Menu } from '../host/index';
import type { CommandName } from '../host/page/commands';
import type { FlashPlayer } from '../options';
import type { SettingsPanel } from '../settings-panel';

/** Bits of Menu.builtins. */
const Builtin = {
  Zoom: 2,
  Quality: 4,
  Play: 8,
  Loop: 16,
  Rewind: 32,
  ForwardAndBack: 64,
  Print: 128,
} as const;

const ANY_BUILTIN = 254;
const ABOVE_PRINT = 126;

/** Commands from this number on read a field of the root timeline (ScriptThread). */
const TIMELINE_FIELD = 100;
const CURRENT_FRAME = TIMELINE_FIELD + 19;
const FRAME_COUNT = TIMELINE_FIELD + 24;

/** A text field's items, in the order of Menu.edit's bits. */
const EDIT_ITEMS = ['Cut', 'Copy', 'Paste', 'Delete', 'Select All'];
const PASTE = 2;

const QUALITIES = ['low', 'medium', 'high'];

/** Settings panel numbers. */
const LAST_PANEL = -1;
const GLOBAL_SETTINGS = 4;

/** Windows lets the chosen item fade away before a window opens: 10 pictures of a recording. */
const FADE = 320;

type Item = contextMenu.MenuItem;

const capitalize = (text: string) => text[0].toUpperCase() + text.slice(1);

/** Collects items, with lines between groups. */
class ItemList {
  readonly items: Item[] = [];

  add(...items: Item[]): void {
    this.items.push(...items);
  }

  /** A line under what is there; a second one is a row of its own. */
  line(): void {
    const last = this.items[this.items.length - 1];
    if (last && !last.divider && !last.line) {
      last.divider = true;
    } else {
      this.items.push({ line: true });
    }
  }
}

interface MovieMenuOptions {
  settings: SettingsPanel;
  player: FlashPlayer;
  host: FlashHost;
  /** Gives the canvas the keyboard focus back. */
  focus: () => void;
  print: () => void;
}

export function createMovieMenu({ player, settings, host, focus, print }: MovieMenuOptions) {
  const { commands } = host;
  const { quality: startQuality = '' } = player.startOpts;
  const canReadClipboard = !!navigator.clipboard?.readText;

  let quality = { autolow: 'low', autohigh: 'high' }[startQuality] ?? (startQuality || 'high');
  let isOpen = false;

  /** The focused text field's Edit menu. Flash Player for Windows leaves the movie's own items out of it. */
  const addEditItems = (list: ItemList, edit: number) => {
    EDIT_ITEMS.forEach((label, i) => {
      const hasText = i !== PASTE || canReadClipboard || !!host.getClipboard();
      list.add({ id: 'edit:' + i, label, divider: i > PASTE, enabled: !!((edit >> i) & 1) && hasText });
    });
  };

  const addMovieItems = (list: ItemList, items: Menu['items']) => {
    for (const { separator, index, caption, enabled } of items) {
      if (separator && list.items.length) {
        list.line();
      }

      list.add({ id: 'item:' + index, label: caption, enabled });
    }
  };

  const addZoom = (list: ItemList) => {
    const { zoomed, at100 } = commands.getPlayState();
    list.add(
      { id: 'zoomIn', label: 'Zoom In' },
      { id: 'zoomOut', label: 'Zoom Out', enabled: zoomed },
      { id: 'zoom100', label: '100%', check: true, checked: at100 },
      { id: 'showAll', label: 'Show All', check: true, checked: !zoomed && !at100 },
    );
  };

  const addQuality = (list: ItemList) => {
    list.add({
      id: 'q',
      label: 'Quality',
      children: QUALITIES.map((name) => ({
        id: 'q:' + name,
        label: capitalize(name),
        group: 'q',
        checked: quality === name,
      })),
    });
  };

  /** For a root timeline of more than one frame. */
  const addTimeline = (list: ItemList, builtins: number, frameCount: number) => {
    const { playing, loop } = commands.getPlayState();
    const frame = commands.run(CURRENT_FRAME);
    const isRunGroup = builtins & (Builtin.Play | Builtin.Loop);
    const isStepGroup = builtins & (Builtin.Rewind | Builtin.ForwardAndBack);
    const isAbove = builtins & (Builtin.Zoom | Builtin.Quality);

    if (isRunGroup && isAbove) {
      list.line();
    }

    if (builtins & Builtin.Play) {
      list.add({ id: 'play', label: 'Play', check: true, checked: playing });
    }

    if (builtins & Builtin.Loop) {
      list.add({ id: 'loop', label: 'Loop', check: true, checked: loop });
    }

    if (isStepGroup && (isAbove || isRunGroup)) {
      list.line();
    }

    if (builtins & Builtin.Rewind) {
      list.add({ id: 'rewind', label: 'Rewind', enabled: frame > 0 });
    }

    if (builtins & Builtin.ForwardAndBack) {
      list.add(
        { id: 'forward', label: 'Forward', enabled: frame < frameCount - 1 },
        { id: 'back', label: 'Back', enabled: frame > 0 },
      );
    }
  };

  /**
   * Between which groups a line goes depends on the switches alone (CorePlayer::AddBuiltInMenuItems): with Zoom,
   * Quality and Print off, a movie of one frame has a line and nothing above it, as in Flash Player.
   */
  const addBuiltins = (list: ItemList, builtins: number) => {
    if (builtins & Builtin.Zoom) {
      addZoom(list);
    }

    if (builtins & Builtin.Zoom && builtins & Builtin.Quality) {
      list.line();
    }

    if (builtins & Builtin.Quality) {
      addQuality(list);
    }

    const frameCount = commands.run(FRAME_COUNT);
    if (frameCount > 1) {
      addTimeline(list, builtins, frameCount);
    }

    if (builtins & Builtin.Print) {
      if (builtins & ABOVE_PRINT) {
        list.line();
      }

      list.add({ id: 'print', label: 'Print...' });
    }

    if (builtins & ANY_BUILTIN) {
      list.line();
    }
  };

  const build = ({ edit, items, builtins }: Menu): Item[] => {
    const list = new ItemList();
    if (edit) {
      addEditItems(list, edit);
    } else {
      addMovieItems(list, items);
    }

    if (list.items.length) {
      list.line();
    }

    if (!edit) {
      addBuiltins(list, builtins);
    }

    list.add(
      { id: 'settings', label: 'Settings...', enabled: settings.canDisplay(player) },
      { id: 'global', label: 'Global Settings...' },
      { id: 'about', label: 'About Reflashed...' },
    );
    return list.items;
  };

  const runEditCommand = async (command: number) => {
    if (command === PASTE && canReadClipboard) {
      try {
        const text = await navigator.clipboard.readText();
        if (text) {
          host.setClipboard(text);
        }
      } catch {
        // refused: what was last copied here
      }
    }

    commands.run('edit', command);
    focus();
  };

  const openWindow = (open: () => unknown) => {
    setTimeout(() => {
      if (!player.stopped) {
        open();
      }
    }, FADE);
  };

  const run = (id: string) => {
    const [command, argument] = id.split(':');
    switch (command) {
      case 'item':
        commands.run('item', Number(argument));
        break;

      case 'q':
        quality = argument;
        commands.run('quality', quality);
        break;

      case 'edit':
        void runEditCommand(Number(argument));
        break;

      case 'print':
        print();
        break;

      case 'settings':
        void settings.show(player, LAST_PANEL);
        break;

      case 'global':
        if (player.startOpts.globalSettings) {
          // a page may open a tab only right after the click
          void settings.show(player, GLOBAL_SETTINGS);
        } else {
          openWindow(() => settings.show(player, GLOBAL_SETTINGS));
        }

        break;

      case 'about':
        openWindow(() => settings.about(player));
        break;

      default:
        commands.run(command as CommandName);
    }
  };

  /** At a place in the window. */
  const show = async (menu: Menu, x: number, y: number): Promise<void> => {
    const items = build(menu);
    player.menu = items.flatMap(({ id }) => id ?? []);
    isOpen = true;
    const chosen = await contextMenu.show(x, y, items).finally(() => {
      isOpen = false;
    });

    // for the tests
    player.canvas.dataset.menu = chosen?.id ?? 'cancel';
    if (chosen?.id) {
      run(chosen.id);
    }
  };

  return { show, isOpen: () => isOpen };
}
