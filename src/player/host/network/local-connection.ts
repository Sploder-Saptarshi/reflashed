// LocalConnection between players (platform/system/local_connection.c).
//
// AIR keeps the names in use and the message on its way in one block of 64,528 bytes a player. All players of the page
// share a master copy, and tabs of the same site tell each other its changes over a BroadcastChannel. A player's block
// is made from the master when it takes the block's lock; what it changed goes back when it lets go.

import { decodeText } from '../../../common/wasm-memory';
import type { HostContext, HostImports } from '../context';

/** Bytes that changed, and where. */
type Change = [offset: number, bytes: Uint8Array<ArrayBuffer>];

type Message =
  /** A tab that has just opened asks for the block. */
  | { type: 'hello' }
  | { type: 'full'; block: Uint8Array }
  | { type: 'changes'; size: number; changes: Change[] };

class MasterBlock {
  bytes: Uint8Array | null = null;
  /** As it was at first: what differs from it is this tab's. */
  private initial: Uint8Array | null = null;
  private channel: BroadcastChannel | null = null;

  constructor() {
    try {
      this.channel = new BroadcastChannel('reflashed-localconnection');
      this.channel.onmessage = ({ data }: MessageEvent<Message>) => this.receive(data);
      this.send({ type: 'hello' });
    } catch {
      // a page without an origin of its own: its players only
      this.channel = null;
    }
  }

  /** The first player's block. */
  create(block: Uint8Array): void {
    this.bytes = block.slice();
    this.initial = block.slice();
    this.send({ type: 'full', block: this.bytes });
  }

  change(changes: Change[], size: number): void {
    this.apply(changes);
    this.send({ type: 'changes', size, changes });
  }

  private apply(changes: Change[]): void {
    for (const [offset, bytes] of changes) {
      this.bytes!.set(bytes, offset);
    }
  }

  private send(message: Message): void {
    this.channel?.postMessage(message);
  }

  private receive(message: Message): void {
    switch (message.type) {
      case 'hello':
        if (this.bytes) {
          this.send({ type: 'full', block: this.bytes });
        }

        break;
      case 'full':
        this.adopt(message.block);
        break;
      case 'changes':
        if (this.bytes?.length === message.size) {
          this.apply(message.changes);
        }
    }
  }

  /** Takes another tab's block, but for the bytes this tab has changed. */
  private adopt(block: Uint8Array): void {
    const { bytes, initial } = this;
    if (!bytes || !initial) {
      this.bytes = block.slice();
      this.initial = block.slice();
    } else if (block.length === bytes.length) {
      this.bytes = block.map((byte, i) => (bytes[i] === initial[i] ? byte : bytes[i]));
    }
  }
}

/** One for the page, also when it has loaded this script twice. */
const page = globalThis as typeof globalThis & { __reflashedLocalConnection?: MasterBlock };

/** Its movie takes the lock every frame, mostly to find nothing: so whole words first. */
function findChanges(before: Uint8Array, now: Uint8Array): Change[] {
  const changes: Change[] = [];
  const words = now.length >> 2;
  const beforeWords = new Int32Array(before.buffer, before.byteOffset, words);
  const nowWords = new Int32Array(now.buffer, now.byteOffset, words);

  for (let i = 0; i < now.length; i++) {
    if (i % 4 === 0) {
      while (i / 4 < words && nowWords[i / 4] === beforeWords[i / 4]) {
        i += 4;
      }
    }

    if (now[i] === before[i]) {
      continue;
    }

    const start = i;
    while (i < now.length && now[i] !== before[i]) {
      i++;
    }

    changes.push([start, now.slice(start, i)]);
  }

  return changes;
}

const describe = ([offset, bytes]: Change) =>
  `${offset}:${bytes.length}:${decodeText(bytes.filter((c) => c >= 32 && c < 127)).slice(0, 40)}`;

export function createLocalConnection({ memory, options, log }: HostContext) {
  const master = (page.__reflashedLocalConnection ??= new MasterBlock());
  /** The block as the player got it with the lock, if it has it. */
  let taken = new Uint8Array(0);
  let isTaken = false;

  const trace = (text: string) => {
    if (options.lcTrace) {
      log('[lc] ' + text);
    }
  };

  trace(`start, master ${master.bytes ? 'present' : 'none'}`);

  const imports: HostImports = {
    // isRelease: 0 when the player takes the lock, 1 when it lets go
    host_lc_sync: (isRelease: number, at: number, size: number) => {
      const block = memory.bytes.subarray(at, at + size);

      if (!isRelease) {
        if (!master.bytes) {
          master.create(block);
        } else if (master.bytes.length === size) {
          block.set(master.bytes);
        }

        if (taken.length !== size) {
          taken = new Uint8Array(size);
        }

        taken.set(block);
        isTaken = true;
        return;
      }

      if (!isTaken || taken.length !== size) {
        return;
      }

      const changes = findChanges(taken, block);
      isTaken = false;
      if (!changes.length) {
        return;
      }

      trace('push ' + changes.map(describe).join(' | '));
      if (master.bytes?.length === size) {
        master.change(changes, size);
      } else {
        master.create(block);
      }
    },

    // the clock of the block's time stamps: 60 a second, the same in every tab
    host_lc_ticks: () => Math.floor(Date.now() * 0.06) >>> 0,
  };

  return { imports };
}
