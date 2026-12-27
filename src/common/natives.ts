// The browser's own classes. A page's scripts share the names with ours, and many a page has a `function Map()` or an
// old library's `Set`, `Request` or `JSON`. The build puts what is exported here in the place of these names in all of our
// code (scripts/bundle.ts), so it works whatever the page does to them.
//
// Left out on purpose: `fetch`, `WebSocket`, `localStorage`, `navigator` and `AudioContext`, which pages replace to
// change what a movie gets or how it sounds, and the classes of the document's own nodes, which are not the same in
// another frame.

/** They work as well when the frame that they are from is gone. */
const LANGUAGE = ['JSON', 'Map', 'Promise', 'Proxy', 'Reflect', 'Set', 'WeakMap', 'WeakSet'] as const;

const BROWSER = [
  'AbortController',
  'Blob',
  'BroadcastChannel',
  'CustomEvent',
  'DecompressionStream',
  'MessageChannel',
  'MutationObserver',
  'Path2D',
  'Request',
  'ResizeObserver',
  'Response',
  'TextDecoder',
  'TextEncoder',
  'URL',
  'URLSearchParams',
  'Worker',
  'XMLHttpRequest',
] as const;

type Name = (typeof LANGUAGE)[number] | (typeof BROWSER)[number];
type Natives = Pick<typeof globalThis, Name>;

declare global {
  // The first of our scripts in a page keeps them for the ones after it.
  var __reflashedNatives: Natives | undefined;
}

const isNative = (value: unknown) =>
  typeof value === 'function' &&
  /\{\s*\[native code\]\s*\}\s*$/.test(Function.prototype.toString.call(value));

function isIntact(name: Name): boolean {
  // by globalThis: the plain names are those exported below
  switch (name) {
    case 'JSON':
      return isNative(globalThis.JSON.parse) && isNative(globalThis.JSON.stringify);
    case 'Reflect':
      return isNative(globalThis.Reflect.get);
    default:
      return isNative(globalThis[name]);
  }
}

/** Those the page has replaced already come from a new, empty frame. */
function collect(): Natives {
  const natives = {} as Record<Name, unknown>;
  const replaced: Name[] = [];
  for (const name of [...LANGUAGE, ...BROWSER]) {
    natives[name] = globalThis[name];
    // not every browser has all of them
    if (natives[name] !== undefined && !isIntact(name)) {
      replaced.push(name);
    }
  }

  if (replaced.length && typeof document !== 'undefined') {
    const frame = document.createElement('iframe');
    frame.style.display = 'none';
    document.documentElement.append(frame);
    const clean = frame.contentWindow as unknown as typeof globalThis;
    for (const name of replaced) {
      natives[name] = clean[name] ?? natives[name];
    }

    if (replaced.every((name) => (LANGUAGE as readonly string[]).includes(name))) {
      frame.remove();
    }
  }

  return natives as Natives;
}

const natives = globalThis.__reflashedNatives ?? collect();
if (!globalThis.__reflashedNatives) {
  Object.defineProperty(globalThis, '__reflashedNatives', { value: natives });
}

export const {
  JSON,
  Map,
  Promise,
  Proxy,
  Reflect,
  Set,
  WeakMap,
  WeakSet,
  AbortController,
  Blob,
  BroadcastChannel,
  CustomEvent,
  DecompressionStream,
  MessageChannel,
  MutationObserver,
  Path2D,
  Request,
  ResizeObserver,
  Response,
  TextDecoder,
  TextEncoder,
  URL,
  URLSearchParams,
  Worker,
  XMLHttpRequest,
} = natives;
