// What the bundler puts in (scripts/build.ts), and what the DOM library does not know.

/** The players' sizes before compression, by file name. */
declare const WASM_BYTES: Record<string, number>;
/** This build has only air_player_nt.wasm. */
declare const ONLY_NO_TAIL_CALLS: boolean;

declare module '*.css' {
  const text: string;
  export default text;
}

// js/player.js puts these on the window; reflashed.js, which loads it, and pages use them there
interface Window {
  Reflashed?: import('./element/config').ReflashedGlobal;
  AIRPlayer?: {
    start(
      canvas: HTMLCanvasElement,
      options: import('./player/options').PlayerOptions,
    ): Promise<import('./player/options').FlashPlayer>;
  };
  FlashSettings?: typeof import('./player/settings').FlashSettings;
  FlashContextMenu?: Pick<typeof import('./menu/context-menu'), 'show' | 'close' | 'isOpen'>;
  SwfSize?: { parse: typeof import('./element/swf-header').parse };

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
