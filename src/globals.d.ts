// What the bundler puts in (scripts/build.ts), and what the DOM library does not know.

/** The sizes before compression of the players that this build has, by file name. */
declare const WASM_BYTES: Record<string, number>;
/** This build has only reflashed_nt.wasm. */
declare const ONLY_NO_TAIL_CALLS: boolean;

declare module '*.svg' {
  const text: string;
  export default text;
}

declare module '*.webp' {
  const url: string;
  export default url;
}

declare module '*.css' {
  const text: string;
  export default text;
}

// js/player.js puts these on the window; reflashed.js, which loads it, and pages use them there
interface Window {
  Reflashed?: import('./element/options/config').ReflashedGlobal;
  ReflashedEngine?: {
    start(
      canvas: HTMLCanvasElement,
      options: import('./player/options').PlayerOptions,
    ): Promise<import('./player/options').FlashPlayer>;
  };
  FlashSettings?: typeof import('./settings').FlashSettings;
  FlashContextMenu?: Pick<typeof import('./windows/context-menu'), 'show' | 'close' | 'isOpen'>;
  SwfSize?: { parse: typeof import('./element/movie/swf-header').parse };

  // Safari
  webkitAudioContext?: typeof AudioContext;
}

interface Document {
  // Safari
  webkitFullscreenElement?: Element | null;
  webkitFullscreenEnabled?: boolean;
  webkitExitFullscreen?(): void;
}

interface ErrorConstructor {
  /** Chromium. */
  stackTraceLimit?: number;
}

interface Navigator {
  getAutoplayPolicy?(type: 'audiocontext' | 'mediaelement'): 'allowed' | 'allowed-muted' | 'disallowed';
}

declare namespace WebAssembly {
  // JavaScript Promise Integration. Chrome 137 and Firefox 153 have it: look first
  const Suspending: new (f: (...args: never[]) => Promise<unknown>) => object;
  const promising: (f: (...args: (number | bigint)[]) => number) => (...args: number[]) => Promise<number>;
}
