// Whether a movie may start ActionScript Workers, which the page has to know before its first frame runs
// (engine/threads.ts). It shows in the names its code uses.

export type WorkerUse =
  | 'never'
  /** A movie that it loads may, or it is packed with LZMA, which browsers do not read. */
  | 'perhaps'
  | 'yes';

/** Names as an ABC's constant pool has them, their length first. */
const CREATE_WORKER = '\x0ccreateWorker';
const LOADER = '\x06Loader';
/** Letters at the end of a piece that may be the start of a name. */
const OVERLAP = CREATE_WORKER.length - 1;

const HEADER_SIZE = 8;
/** The first with ActionScript 3. */
const AS3_VERSION = 9;

/** `body`: may be cut off or have something behind it. Flash plays what there is. */
async function usedIn(body: ReadableStream<Uint8Array<ArrayBuffer>>): Promise<WorkerUse> {
  const latin1 = new TextDecoder('latin1');
  const reader = body.getReader();
  let use: WorkerUse = 'never';
  let end = '';
  for (;;) {
    const { value } = await reader.read().catch(() => ({ value: undefined }));
    if (!value) {
      return use;
    }

    const text = end + latin1.decode(value);
    if (text.includes(CREATE_WORKER)) {
      void reader.cancel();
      return 'yes';
    }

    if (text.includes(LOADER)) {
      use = 'perhaps';
    }

    end = text.slice(-OVERLAP);
  }
}

export async function workerUse(swf: Uint8Array): Promise<WorkerUse> {
  const [packing, , , version] = swf;
  if (version < AS3_VERSION) {
    return 'never';
  }

  const body = new Blob([swf.slice(HEADER_SIZE)]).stream();
  switch (String.fromCharCode(packing)) {
    case 'F':
      return usedIn(body);
    case 'C':
      return usedIn(body.pipeThrough(new DecompressionStream('deflate')));
    default:
      return 'perhaps';
  }
}
