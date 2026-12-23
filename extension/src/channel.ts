// How page.ts (the page's own world) and bridge.ts (the extension's) talk: DOM events whose name only the two know. They
// meet at document_start, before any script of the page runs. The events are synchronous, so a question can be answered at
// once where the ActionScript JIT needs it.

/** page.ts: is the bridge there? */
export const HELLO = 'reflashed-hello';
/** bridge.ts: yes, and the channel's name is in `detail`. */
export const HI = 'reflashed-hi';

export const questionEvent = (channel: string) => channel + 'q';
export const answerEvent = (channel: string) => channel + 'a';

/** Answered by a later event. */
export interface Questions {
  /** Opens the extension's options. */
  options(q: object): Promise<void>;
  /** The visitor's player options. */
  settings(q: object): Promise<Record<string, unknown>>;
  /** Adds the player's script to the page. */
  player(q: object): Promise<void>;
  asset(q: { name: string }): Promise<ArrayBuffer>;
  /** An asset, compiled. */
  module(q: { name: string }): Promise<WebAssembly.Module>;
  /** The address of the extension's player page for this hash. */
  page(q: { hash: string }): Promise<string>;
  fetch(q: PageFetch): Promise<PageFetchAnswer>;
}

/** Answered before dispatchEvent() returns. */
export interface InstantQuestions {
  compile(q: { bytes: BufferSource }): WebAssembly.Module;
  asset(q: { name: string }): Uint8Array;
}

export interface PageFetch {
  url: string;
  method: string;
  headers: Record<string, string>;
  body?: ArrayBuffer | Uint8Array;
}

export interface PageFetchAnswer {
  status: number;
  url: string;
  headers: [name: string, value: string][];
  body: ArrayBuffer;
}

export type Question = { id: number; op: string; instant?: boolean } & Record<string, unknown>;
export type Answer = { id: number; value?: unknown; error?: string };
