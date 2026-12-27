// What the parts of the host share.

import { WasmMemory } from '../../common/wasm-memory';
import type { Gles } from '../../gl/gles';
import type { PlayerExports } from '../options';
import type { HostOptions } from './host-options';

/**
 * Functions the player imports (`host_...`), by name. Numbers are pointers into its memory unless they say otherwise;
 * declared with their real parameters, hence `never`.
 */
export type HostImports = Record<string, (...args: never[]) => number | void>;

export class HostContext {
  readonly memory = new WasmMemory<PlayerExports>();
  readonly log: (text: string) => void;
  /** performance.now() at the start; the player's clock counts from it. */
  readonly startedAt = performance.now();
  gl!: Gles;
  /** The player has stopped for good. */
  closed = false;

  constructor(readonly options: HostOptions) {
    this.log = options.log ?? ((text) => console.log(text));
  }

  get exports() {
    return this.memory.exports;
  }

  get now(): number {
    return performance.now() - this.startedAt;
  }

  /** For what matters only when looking for a fault. */
  readonly logVerbose = (text: string): void => {
    if (this.options.verbose) {
      this.log(text);
    }
  };
}

export const errorMessage = (e: unknown): string => (e instanceof Error ? e.message : String(e));
