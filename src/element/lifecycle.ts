// The loading and starting of an element's movie, and what ends them. The states (element.state, set only through
// element._set) and what moves between them:
//
//   idle, ready, error   load()     -> loading ('runtime', then 'swf' for an address)
//   loading              ...        -> ready: the movie is in, but waits for a click; else starting, by play()
//   idle                 load()     -> running: the movie plays in a frame of the extension's, with no steps between
//   loading, ready       play()     -> starting; only once the movie is in
//   starting             ...        -> running
//   loading, starting    a failure  -> error
//   running              a crash    -> error
//   any                  destroy()  -> idle
//
// load() while starting or running throws. Each load() and destroy() begins a new turn: what was under way for an
// earlier one ends at its next step, unseen. Taken out of the page, a starting or running movie is destroyed, and
// played again once it is back.

import { parse as parseHeader, type SwfHeader } from '../common/swf-header';
import { TINY_PX, canAutoplay, isUnclickable } from './autoplay';
import { isBytes, type MovieBytes, MovieFile } from './movie/movie-file';
import { collectParams } from './options/collect-params';
import { extension, logError } from './options/config';
import type { LoadOptions, ReflashedPlayer } from './player-element';
import { isStarting, loadPlayerScript, loadWasm, startInTurn } from './runtime';
import {
  advance,
  describeLoading,
  type Loading,
  type LoadingStage,
  MOVIE_LABEL,
  newLoading,
} from './screen/loading';
import type { Overlay } from './screen/overlay';
import { describeDownload, formatSize } from './screen/start-screen';

/** What this asks of the element, besides its members that others may use too. */
export interface ElementParts {
  /** The screen over the movie. */
  screen: Overlay;
  fitSize(): void;
  setSwfSize(size: SwfHeader | null): void;
  /** Puts the extension's frame on the stage; removeFrame takes it away again. */
  addFrame(frame: HTMLIFrameElement): void;
  removeFrame(): void;
  /**
   * Makes the player of element._file and puts it in element.instance; leaves none behind once isCurrent() says no.
   * `beforeStart` is waited for when all that it needs is in.
   */
  makePlayer(
    isCurrent: () => boolean,
    beforeStart: () => Promise<void>,
    onError: (error: unknown) => void,
  ): Promise<void>;
}

/** The water goes up in 0.4 s (player-element.css) and stands a moment. */
const FILL_MS = 500;

export class Lifecycle {
  /** It has been in the page. */
  wasConnected = false;
  /** Taken out of the page while it ran. */
  private _gone = false;
  private _load: Loading | null = null;
  private _starting?: Promise<ReflashedPlayer>;
  /** Goes up with each load and destroy(). */
  private _turn = 0;
  /** Ends the wait under way: for a click, or for the extension's frame. */
  private _endWait?: () => void;

  constructor(
    private readonly _element: ReflashedPlayer,
    private readonly _parts: ElementParts,
  ) {}

  // ---- in the page

  connected(onFirst: () => void): void {
    if (!this.wasConnected) {
      this.wasConnected = true;
      onFirst();
    }

    if (this._gone) {
      this._gone = false;
      this._element.play().catch(() => {});
    }
  }

  /** The element is out of the page to stay. */
  removed(): void {
    if (this._element.instance || this._element.state === 'starting') {
      this._element.destroy();
      this._gone = true;
    }
  }

  // ---- turns

  /** Ends the load or start under way; gives the number of what comes now. */
  private _supersede() {
    this._gone = false;
    this._endWait?.();
    // a movie in a frame goes with its frame
    this._parts.removeFrame();
    return ++this._turn;
  }

  /** For destroy(). */
  end(): void {
    this._supersede();
    this._load = null;
  }

  /** Waits for what `listen` has call `end`, or for _endWait. It gives what stops the listening. */
  private _wait(listen: (end: () => void) => () => void): Promise<void> {
    return new Promise((resolve) => {
      const end = () => {
        unlisten();
        this._endWait = undefined;
        resolve();
      };
      this._endWait = end;
      const unlisten = listen(end);
    });
  }

  // ---- loading

  async load(source: string | MovieBytes, options: LoadOptions = {}): Promise<ReflashedPlayer> {
    const element = this._element;
    if (element.state === 'running' || element.state === 'starting') {
      throw new Error('player already running (destroy() first)');
    }

    const turn = this._supersede();
    element._given ??= { ...element.params };
    if (options.config) {
      element.config = { ...element.config, ...options.config };
    }

    await collectParams(element, options.params);
    if (turn !== this._turn) {
      return element;
    }

    element.swfBase = options.swfBase || element.swfBase;
    this._parts.fitSize();
    try {
      const url = isBytes(source) ? null : new URL(source, location.href).href;
      const frame = url && (await extension?.frame(element, url));
      if (turn !== this._turn) {
        return element;
      }

      if (frame) {
        await this._showFrame(frame);
        if (turn === this._turn) {
          element._set('running', url);
        }

        return element;
      }

      element._set('loading', 'runtime');
      this._load = newLoading();
      element._file = MovieFile.from(element, source);

      // the player comes in beside the movie
      if (this._mayStart()) {
        loadWasm().catch(() => {});
      }

      const script = loadPlayerScript();
      script.catch(() => {});

      if (!isBytes(source)) {
        this._addVariables(new URL(source, location.href));
        element._set('loading', 'swf');
        this.progress();
      }

      const bytes = await element._file.download(this._load.movie, () => this.progress());
      if (turn !== this._turn) {
        return element;
      }

      this.progress();

      const size = await parseHeader(bytes);
      if (turn !== this._turn) {
        return element;
      }

      this._parts.setSwfSize(size);
      element.swfBase ||= element.params.base
        ? new URL(element.params.base, element.swfUrl || location.href).href.replace(/\/?$/, '/')
        : element.swfUrl || location.href;

      await script;
      if (turn === this._turn && !this._mayStart()) {
        await this._waitForClick(bytes.length);
      }

      return turn === this._turn ? await element.play() : element;
    } catch (e) {
      // a load that another has replaced fails unseen
      if (turn !== this._turn) {
        return element;
      }

      this._fail(e);
      throw e;
    }
  }

  /** The movie plays in a frame of the extension's (takeover/page/wasm.ts). Waits until that has loaded. */
  private async _showFrame(frame: HTMLIFrameElement) {
    this._element._hideScreen();
    if (this._element.option('showLoading') === false) {
      this._element._clearBackground();
    }

    await this._wait((end) => {
      frame.onload = end;
      this._parts.addFrame(frame);
      return () => {};
    });
  }

  private _mayStart() {
    const autoplay = this._element.option('autoplay');
    return (
      autoplay === 'on' ||
      autoplay === true ||
      (autoplay === 'auto' && (canAutoplay() || isUnclickable(this._element)))
    );
  }

  /** Flash gives a movie the variables of its address too (loaderInfo.parameters). */
  private _addVariables(url: URL) {
    const { params } = this._element;
    const query = url.search.slice(1);
    if (query && !/(^|&)flashvars=/.test(query)) {
      params.flashvars = params.flashvars ? params.flashvars + '&' + query : query;
    }
  }

  private async _waitForClick(size: number) {
    const element = this._element;
    element._set('ready', 'click to play');

    const swf = element.swfSize;
    const facts = ['Click to play', formatSize(size), swf && `${swf.w} × ${swf.h}`];
    this._parts.screen.show('play', MOVIE_LABEL, facts.filter(Boolean).join(' · '));
    await this._wait((end) => {
      element.ov.addEventListener('click', end);
      return () => element.ov.removeEventListener('click', end);
    });
  }

  // ---- starting

  async play(): Promise<ReflashedPlayer> {
    const element = this._element;
    if (element.state === 'running') {
      return element;
    }

    if (element.state === 'starting') {
      return this._starting!;
    }

    if (!element._file?.isLoaded) {
      throw new Error('nothing loaded');
    }

    // the load that waits for a click goes on, and finds the movie starting
    this._endWait?.();
    const turn = this._turn;
    const isCurrent = () => turn === this._turn;
    element._set('starting');
    if (!this._load) {
      this._load = newLoading();
      this._load.movie.done = true;
    }

    this.progress(isStarting() ? 'wait' : 'player');

    this._starting = startInTurn(async () => {
      try {
        if (!isCurrent()) {
          return element;
        }

        this.progress('player');
        await this._parts.makePlayer(
          isCurrent,
          () => {
            this.progress('start');
            return this._filled();
          },
          (error) => {
            if (isCurrent()) {
              this._fail(error);
            }
          },
        );
        if (!isCurrent()) {
          return element;
        }

        this._load = null;
        element._hideScreen();
        element._set('running', element._file!.name);
        if (this.wasConnected && !element.isConnected) {
          element.disconnectedCallback();
        }

        return element;
      } catch (e) {
        if (!isCurrent()) {
          return element;
        }

        this._fail(e);
        throw e;
      }
    });
    return this._starting;
  }

  private _fail(error: unknown) {
    const message = (error as Error)?.message || String(error);
    this._element._set('error', message);
    this._load = null;
    // the screen names no files: a failed request's message starts with the movie's path
    this._parts.screen.show('err', 'Flash content failed to load: ' + message.replace(/^\/\S*: /, ''));
    logError(error);
  }

  // ---- the loading screen

  /**
   * Where the start is, by what has come in: 30 % the movie, 55 % the player (once a page), the rest its start. Also as
   * an event, for pages that draw their own screen.
   */
  progress(stage?: LoadingStage): void {
    const load = this._load;
    if (!load || this._element.state === 'ready') {
      return;
    }

    load.stage = stage || load.stage;

    advance(load);
    const [message, download] = describeLoading(load);

    this._element.dispatchEvent(
      new CustomEvent('reflashed-progress', {
        detail: {
          fraction: load.fraction,
          message,
          loaded: download?.loaded ?? 0,
          total: download?.total ?? 0,
        },
      }),
    );

    const { screen } = this._parts;
    if (this._element.option('showLoading') === false) {
      screen.hideAll();
    } else {
      // the water is full when the movie is about to start: that takes no time anyone can measure
      const water = load.stage === 'start' ? 1 : load.fraction;
      screen.show('load', message, download ? describeDownload(download) : '', water);
    }
  }

  /**
   * Waits for the water to be seen at the top. The engine's start can take a few milliseconds where all is at hand (the
   * extension), and the screen would be gone with the glass half full.
   */
  private async _filled(): Promise<void> {
    const element = this._element;
    const unseen =
      element.option('showLoading') === false || document.hidden || element.offsetWidth < TINY_PX;
    if (!unseen) {
      await new Promise((resolve) => setTimeout(resolve, FILL_MS));
    }
  }
}
