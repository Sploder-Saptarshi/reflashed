// What the page asks of the player: the context menu's commands, and the methods of the plug-in's JavaScript API.

import type { HostContext } from '../context';

/** reflashed_player_cmd's numbers (platform/page/player_commands.c). */
const COMMANDS = {
  zoomIn: 1,
  zoomOut: 2,
  zoom100: 3,
  play: 4,
  loop: 5,
  rewind: 6,
  /** 'low', 'medium', 'high' or 'best'. */
  quality: 7,
  forward: 8,
  back: 9,
  /** A movie's own menu item, by its index. */
  item: 10,
  state: 11,
  /** One of the text commands, by its number (text_fields.c). */
  edit: 12,
  storage: 13,
  showAll: 14,
  /** 0: ended, 2: the visitor's click let it begin. */
  fullscreen: 15,
} as const;

export type CommandName = keyof typeof COMMANDS;

/** What the context menu shows ticks by. */
export interface PlayState {
  loop: boolean;
  playing: boolean;
  zoomed: boolean;
  at100: boolean;
}

/** Arguments of a method in platform/page/page_methods.c, which has the methods' numbers. */
export interface PageCall {
  a?: string | null;
  b?: string | null;
  n?: number;
  v?: number[];
  /** The method gives a text. */
  text?: boolean;
}

export function createCommands({ memory }: HostContext, isRunning: () => boolean) {
  /** A command by its name, or by its number. */
  const run = (command: CommandName | number, argument: string | number = 0): number => {
    const { reflashed_player_cmd: call } = memory.exports;
    const number = typeof command === 'number' ? command : COMMANDS[command];

    return typeof argument === 'string'
      ? memory.withString(argument, (at) => call(number, at))
      : call(number, argument);
  };

  const getPlayState = (): PlayState => {
    const bits = run('state');
    return {
      loop: !!(bits & 1),
      playing: !!(bits & 2),
      zoomed: !!(bits & (1 << 16)),
      at100: !!(bits & (1 << 17)),
    };
  };

  const callMethod = (method: number, { a, b, n = 0, v = [], text }: PageCall = {}) => {
    if (!isRunning()) {
      return text ? null : -1;
    }

    const { exports } = memory;
    const texts = [a, b].map((value) => (value == null ? 0 : memory.allocateString(value)));
    const result: number = exports.reflashed_page_call(
      method,
      ...texts,
      ...[n, v[0], v[1], v[2], v[3]].map((value) => value | 0),
    );

    texts.filter(Boolean).forEach((at) => exports.free(at));
    if (!text) {
      return result;
    }

    const answer = exports.reflashed_page_text();
    return answer ? memory.string(answer) : null;
  };

  return { run, getPlayState, callMethod };
}
