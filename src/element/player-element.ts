// <reflashed-player>: one movie. docs/API.md describes what a page may use of it.
//
// ExternalInterface callbacks of the movie become methods of the element. Names of our own that a page need not know
// start with "_", so that they do not meet a movie's.

import { addStyles } from '../common/styles';
import { isTransparent } from '../common/wmode';
import { WINDOW_HOST_ID } from '../windows/ids';
import type { PageCall } from '../player/host/page/commands';
import type { FlashPlayer } from '../player/options';
import { canAutoplay, isUnclickable, TINY_PX } from './autoplay';
import { FlashPluginElement } from './flash-api';
import { isBytes, type MovieBytes, MovieFile } from './movie/movie-file';
import { parse as parseHeader, type SwfHeader } from './movie/swf-header';
import { collectParams } from './options/collect-params';
import {
  attributeName,
  attributeValue,
  config,
  extension,
  logError,
  Reflashed,
  type ReflashedConfig,
  TAG,
  visitorOptions,
} from './options/config';
import { cssSize, HTML_PARAMS, type HtmlParams } from './options/html-params';
import { playerOptions } from './options/player-options';
import css from './player-element.css';
import { assetUrl, isStarting, loadGlSignatures, loadPlayerScript, loadWasm, startInTurn } from './runtime';
import {
  advance,
  describeLoading,
  type Loading,
  type LoadingStage,
  MOVIE_LABEL,
  newLoading,
} from './screen/loading';
import { Overlay } from './screen/overlay';
import { describeDownload, formatSize } from './screen/start-screen';
import { ElementSize, PLACEHOLDER, type View } from './size/element-size';
import { Letterbox } from './size/letterbox';

export type PlayerState = 'idle' | 'loading' | 'ready' | 'starting' | 'running' | 'error';

export interface LoadOptions {
  config?: Partial<ReflashedConfig>;
  params?: HtmlParams;
  /** What `base` is relative to. */
  swfBase?: string;
}

const READY_STATES: Record<PlayerState, number> = {
  idle: 0,
  loading: 1,
  ready: 2,
  starting: 3,
  running: 4,
  error: -1,
};

/** The water goes up in 0.4 s (player-element.css) and stands a moment. */
const FILL_MS = 500;

export class ReflashedPlayer extends FlashPluginElement {
  state: PlayerState = 'idle';
  /** The running player. */
  instance: { player: FlashPlayer; canvas: HTMLCanvasElement } | null = null;
  /** The stage's size in the SWF's header. */
  swfSize: SwfHeader | null = null;
  swfBase?: string;
  params: HtmlParams = {};
  config: Partial<ReflashedConfig> = {};
  /** The page's element this one replaced. */
  original?: Element;
  canvas: HTMLCanvasElement;
  /** The screen over the movie. */
  ov: HTMLElement;
  onLog: ((text: string) => void) | null = null;
  onFSCommand?: (command: string, args: string) => void;

  /** Names of the ExternalInterface callbacks (player/host adds them). */
  __eiCbs?: Set<string>;
  /** More fscommand listeners, and what receives trace(): Ruffle's API (extension/src/page/ruffle). */
  _fs?: ((command: string, args: string) => void)[];
  _tracer?: ((text: string) => void) | null;
  /** The movie is transparent though its parameters do not say so. */
  _clear = false;

  _file: MovieFile | null = null;
  /** The parameters before load() added its own. */
  _given?: HtmlParams;

  private _volume: number | null = null;
  private _paused = false;
  private _connected = false;
  /** Taken out of the page while it ran. */
  private _gone = false;
  private _load: Loading | null = null;
  private _starting?: Promise<this>;
  /** Goes up with each load and destroy(): what was under way for an earlier one ends at its next step. */
  private _turn = 0;
  private _endWait?: () => void;
  private readonly _size: ElementSize;
  private readonly _screen: Overlay;
  private readonly _bars: Letterbox;

  private readonly _onWindowResize = () => this._size.fit();

  constructor() {
    super();

    const root = this.attachShadow({ mode: 'open' });
    root.innerHTML =
      `<div class="stage"><canvas width="${PLACEHOLDER.width}" height="${PLACEHOLDER.height}" tabindex="0"></canvas></div>` +
      '<div class="ov" hidden></div>';
    addStyles(root, css);

    this.canvas = root.querySelector('canvas')!;
    this.ov = root.querySelector('.ov')!;

    const stage = root.querySelector<HTMLElement>('.stage')!;
    this._bars = new Letterbox(stage);
    this._size = new ElementSize(
      this,
      () => this.canvas,
      (view) => this._onResize(view),
    );
    this._screen = new Overlay(this.ov, stage, (isBare) => this._size.setBackground(!isBare && !this._clear));
    new ResizeObserver(() => this._size.fit()).observe(this);
  }

  // ---- in the page

  connectedCallback() {
    if (!Reflashed.players.includes(this)) {
      Reflashed.players.push(this);
    }

    if (!this._connected) {
      this._connected = true;

      this._size.open();
      if (extension || this.option('showLoading') === false) {
        this._screen.hideMovie();
      }
    }

    if (this._gone) {
      this._gone = false;
      this.play().catch(() => {});
    }

    // zooming the page or moving to another screen changes devicePixelRatio and resizes the window
    addEventListener('resize', this._onWindowResize);
    this._size.fit();
  }

  /**
   * Taken out of the page the movie stops, as in Flash, unless it was only moved; put back later, it starts again. The
   * page's list lets it go, so that it can be freed.
   */
  disconnectedCallback() {
    removeEventListener('resize', this._onWindowResize);
    setTimeout(() => {
      if (this.isConnected) {
        return;
      }

      const at = Reflashed.players.indexOf(this);
      if (at >= 0) {
        Reflashed.players.splice(at, 1);
      }

      if (this.instance || this.state === 'starting') {
        this.destroy();
        this._gone = true;
      }
    });
  }

  static get observedAttributes() {
    return ['width', 'height', 'src', 'data'];
  }

  attributeChangedCallback(name: string, before: string | null, value: string | null) {
    if (before === value || value === null) {
      return;
    }

    if (name === 'width' || name === 'height') {
      const size = cssSize(value);
      if (size) {
        this._size.setByPage(name, size);
      }
    } else if (this._connected && this.original) {
      void this._reload(value);
    }
  }

  // ---- its size

  protected get _defaultSize() {
    return this._size.own;
  }

  private _onResize(view: View) {
    this.instance?.player.resize();
    this.dispatchEvent(new CustomEvent('reflashed-resize', { detail: view }));
  }

  /** The page shows through a transparent movie, also while it loads. */
  _clearBackground() {
    this._clear = true;
    this._size.setBackground(false);
  }

  private _setSwfSize(size: SwfHeader | null) {
    this.swfSize = size;
    if (size) {
      this.dispatchEvent(new CustomEvent('loadedmetadata', { detail: size }));
      this.dispatchEvent(new CustomEvent('loadeddata'));
    }

    this._size.setSwf(size);
  }

  /**
   * letterbox 'on': black over what lies outside the stage. As Ruffle, only while the movie is shown whole and in the
   * middle: one that sets another scale mode or alignment fills the page's room itself.
   */
  _letterbox() {
    const exports = this.instance?.player.exports;
    const { view } = this._size;
    const swf = this.swfSize;

    if (
      exports &&
      view &&
      swf &&
      !(exports.reflashed_page_scale() & 255) &&
      !isTransparent(this.params.wmode)
    ) {
      this._bars.draw(view, swf);
    } else {
      this._bars.clear();
    }
  }

  // ---- state and events

  get readyState() {
    return READY_STATES[this.state] ?? 0;
  }

  /** Where the movie is from. */
  get swfUrl() {
    return this._file?.url ?? null;
  }

  get metadata() {
    return this.swfSize;
  }

  get isPlaying() {
    return this.state === 'running' && !this._paused;
  }

  get volume() {
    return this._volume ?? +this.option('volume');
  }

  set volume(value: number) {
    const volume = Math.max(0, Math.min(1, +value));
    if (Number.isNaN(volume)) {
      return;
    }

    this._volume = volume;
    this.instance?.player.setVolume(volume);
    this.dispatchEvent(new CustomEvent('volumechange'));
  }

  pause() {
    this._paused = true;
    this.instance?.player.pause();
    this.dispatchEvent(new CustomEvent('pause'));
  }

  resume() {
    this._paused = false;
    this.instance?.player.resume();
    this.dispatchEvent(new CustomEvent('playing'));
  }

  _set(state: PlayerState, message?: string) {
    this.state = state;
    this.dataset.state = state;
    this.dispatchEvent(new CustomEvent('reflashed-state', { detail: { state, message } }));
    if (state === 'running') {
      this.dispatchEvent(new CustomEvent('ready'));
      this.dispatchEvent(new CustomEvent('playing'));
      if (this._paused) {
        this.pause();
      }
    }
  }

  private _error(error: unknown) {
    const message = (error as Error)?.message || String(error);
    this._set('error', message);
    this._load = null;
    // the screen names no files: a failed request's message starts with the movie's path
    this._screen.show('err', 'Flash content failed to load: ' + message.replace(/^\/\S*: /, ''));
    logError(error);
  }

  private _log(text: string) {
    const trace = /^\[NSLog\] ([\s\S]*)/.exec(text);
    if (trace && !/^ *function-scope = /.test(trace[1])) {
      this.dispatchEvent(new CustomEvent('reflashed-trace', { detail: trace[1].replace(/\n$/, '') }));
    }

    if (config().verbose) {
      console.debug('[reflashed]', text.trimEnd());
    }

    this.onLog?.(text);
  }

  /**
   * An option: the visitor's, or else the site's. A site's own window colour comes first unless the visitor says not.
   */
  option<K extends keyof ReflashedConfig & string>(name: K): ReflashedConfig[K] {
    const chosen = visitorOptions();
    if (name === 'windowColor' && chosen.siteWindowColor !== false && this._siteOption(name)) {
      return this._siteOption(name);
    }

    const visitors = chosen[name];
    return visitors !== undefined ? visitors : this._siteOption(name);
  }

  /** This player's config, its attribute, or the page's config. */
  private _siteOption<K extends keyof ReflashedConfig & string>(name: K): ReflashedConfig[K] {
    const own = this.config?.[name];
    if (own !== undefined) {
      return own;
    }

    const attribute = attributeName(name);
    if (this.hasAttribute(attribute) && !(HTML_PARAMS as readonly string[]).includes(attribute)) {
      const value = attributeValue(attribute, this.getAttribute(attribute)!);
      if (value !== undefined) {
        return value;
      }
    }

    return config()[name];
  }

  // ---- the screen over the movie

  /** The movie shows, from its first frame on. */
  _hideScreen() {
    this._screen.showMovie(() => this.instance?.player);
  }

  /**
   * Where the start is, by what has come in: 30 % the movie, 55 % the player (once a page), the rest its start. Also as
   * an event, for pages that draw their own screen.
   */
  _progress(stage?: LoadingStage) {
    const load = this._load;
    if (!load || this.state === 'ready') {
      return;
    }

    load.stage = stage || load.stage;

    advance(load);
    const [message, download] = describeLoading(load);

    this.dispatchEvent(
      new CustomEvent('reflashed-progress', {
        detail: {
          fraction: load.fraction,
          message,
          loaded: download?.loaded ?? 0,
          total: download?.total ?? 0,
        },
      }),
    );

    if (this.option('showLoading') === false) {
      this._screen.hideAll();
    } else {
      // the water is full when the movie is about to start: that takes no time anyone can measure
      const water = load.stage === 'start' ? 1 : load.fraction;
      this._screen.show('load', message, download ? describeDownload(download) : '', water);
    }
  }

  /**
   * Waits for the water to be seen at the top. The engine's start can take a few milliseconds where all is at hand (the
   * extension), and the screen would be gone with the glass half full.
   */
  private async _filled(): Promise<void> {
    const unseen = this.option('showLoading') === false || document.hidden || this.offsetWidth < TINY_PX;
    if (!unseen) {
      await new Promise((resolve) => setTimeout(resolve, FILL_MS));
    }
  }

  // ---- calls into the movie

  protected _call(op: number, args?: PageCall) {
    const player = this.instance?.player;
    if (!player || player.stopped) {
      return args?.text ? null : undefined;
    }

    return player.call(op, args);
  }

  /** Calls what the movie registered with ExternalInterface.addCallback; element.name(...args) works as well. */
  callExternal(name: string, ...args: unknown[]) {
    if (!this.instance) {
      throw new Error('player not running');
    }

    const callback = (this as unknown as Record<string, unknown>)[name];
    if (typeof callback !== 'function') {
      throw new Error('no ExternalInterface callback ' + name);
    }

    return callback.apply(this, args);
  }

  get callbacks() {
    return this.__eiCbs ? [...this.__eiCbs] : [];
  }

  // ---- loading

  /** Plays a movie: an address, relative to the page, or its bytes. May wait for a click (option `autoplay`). */
  load(source: string | MovieBytes, options?: LoadOptions): Promise<this> {
    return this._loadMovie(source, options);
  }

  /** Plays another movie in place of this one, with the parameters the page gave the first. */
  async _reload(source: string | MovieBytes, options?: LoadOptions) {
    // a player that never had a movie has none to end, and destroy() would uncover its empty stage, black
    if (this.state !== 'idle') {
      this.destroy();
    }

    this.params = { ...this._given };
    if (!this.params.base) {
      this.swfBase = undefined;
    }

    const absolute = typeof source === 'string' ? new URL(source, document.baseURI).href : source;
    // not load(): Ruffle's API has put its own in its place
    return this._loadMovie(absolute, options).catch(logError);
  }

  private async _loadMovie(source: string | MovieBytes, options: LoadOptions = {}): Promise<this> {
    if (this.state === 'running' || this.state === 'starting') {
      throw new Error('player already running (destroy() first)');
    }

    const turn = this._supersede();
    this._given ??= { ...this.params };
    if (options.config) {
      this.config = { ...this.config, ...options.config };
    }

    await collectParams(this, options.params);
    if (turn !== this._turn) {
      return this;
    }

    this.swfBase = options.swfBase || this.swfBase;
    this._size.fit();
    try {
      const url = isBytes(source) ? null : new URL(source, location.href).href;
      const frame = url && (await extension?.frame(this, url));
      if (turn !== this._turn) {
        return this;
      }

      if (frame) {
        await this._showFrame(frame);
        if (turn === this._turn) {
          this._set('running', url);
        }

        return this;
      }

      this._set('loading', 'runtime');
      this._load = newLoading();
      this._file = MovieFile.from(this, source);

      // the player comes in beside the movie
      if (this._mayStart()) {
        loadWasm().catch(() => {});
      }

      const script = loadPlayerScript();
      script.catch(() => {});

      if (!isBytes(source)) {
        this._addVariables(new URL(source, location.href));
        this._set('loading', 'swf');
        this._progress();
      }

      const bytes = await this._file.download(this._load.movie, () => this._progress());
      if (turn !== this._turn) {
        return this;
      }

      this._progress();

      const size = await parseHeader(bytes);
      if (turn !== this._turn) {
        return this;
      }

      this._setSwfSize(size);
      this.swfBase ||= this.params.base
        ? new URL(this.params.base, this.swfUrl || location.href).href.replace(/\/?$/, '/')
        : this.swfUrl || location.href;

      await script;
      if (turn === this._turn && !this._mayStart()) {
        await this._waitForClick(bytes.length);
      }

      return turn === this._turn ? await this.play() : this;
    } catch (e) {
      // a load that another has replaced fails unseen
      if (turn !== this._turn) {
        return this;
      }

      this._error(e);
      throw e;
    }
  }

  /** The movie plays in a frame of the extension's (extension/src/page/wasm.ts). Waits until that has loaded. */
  private async _showFrame(frame: HTMLIFrameElement) {
    this._hideScreen();
    if (this.option('showLoading') === false) {
      this._clearBackground();
    }

    await new Promise<void>((resolve) => {
      this._endWait = () => {
        this._endWait = undefined;
        resolve();
      };
      frame.onload = this._endWait;
      this.shadowRoot!.querySelector('.stage')!.append(frame);
    });
  }

  /** Ends the load or start under way; gives the number of what comes now. */
  private _supersede() {
    this._gone = false;
    this._endWait?.();
    // a movie in a frame goes with its frame
    this.shadowRoot!.querySelector('.stage > iframe')?.remove();
    return ++this._turn;
  }

  private _mayStart() {
    const autoplay = this.option('autoplay');
    return (
      autoplay === 'on' ||
      autoplay === true ||
      (autoplay === 'auto' && (canAutoplay() || isUnclickable(this)))
    );
  }

  /** Flash gives a movie the variables of its address too (loaderInfo.parameters). */
  private _addVariables(url: URL) {
    const query = url.search.slice(1);
    if (query && !/(^|&)flashvars=/.test(query)) {
      this.params.flashvars = this.params.flashvars ? this.params.flashvars + '&' + query : query;
    }
  }

  private async _waitForClick(size: number) {
    this._set('ready', 'click to play');

    const swf = this.swfSize;
    const facts = ['Click to play', formatSize(size), swf && `${swf.w} × ${swf.h}`];
    this._screen.show('play', MOVIE_LABEL, facts.filter(Boolean).join(' · '));
    await new Promise<void>((resolve) => {
      this._endWait = () => {
        this.ov.removeEventListener('click', this._endWait!);
        this._endWait = undefined;
        resolve();
      };
      this.ov.addEventListener('click', this._endWait);
    });
  }

  // ---- running

  async play(): Promise<this> {
    if (this.state === 'running') {
      return this;
    }

    if (this.state === 'starting') {
      return this._starting!;
    }

    if (!this._file?.isLoaded) {
      throw new Error('nothing loaded');
    }

    // the load that waits for a click goes on, and finds the movie starting
    this._endWait?.();
    const turn = this._turn;
    this._set('starting');
    if (!this._load) {
      this._load = newLoading();
      this._load.movie.done = true;
    }

    this._progress(isStarting() ? 'wait' : 'player');

    this._starting = startInTurn(async () => {
      try {
        if (turn !== this._turn) {
          return this;
        }

        this._progress('player');
        await this._start(turn);
        if (turn !== this._turn) {
          return this;
        }

        this._load = null;
        this._hideScreen();
        this._set('running', this._file!.name);
        if (this._connected && !this.isConnected) {
          this.disconnectedCallback();
        }

        return this;
      } catch (e) {
        if (turn !== this._turn) {
          return this;
        }

        this._error(e);
        throw e;
      }
    });
    return this._starting;
  }

  /** Makes the player; leaves none behind where another turn has begun meanwhile. */
  private async _start(turn: number) {
    const file = this._file!;
    const bytes = await file.read();
    if (turn !== this._turn) {
      return;
    }

    const canvas = this._freshCanvas();
    if (isTransparent(this.params.wmode)) {
      this.style.background = 'transparent';
    }

    const view = this._size.measureForStart();
    const [wasm, sigs] = await Promise.all([loadWasm(), loadGlSignatures(), loadPlayerScript()]);
    this._progress('start');
    await this._filled();
    if (turn !== this._turn) {
      return;
    }

    const player = await window.ReflashedEngine!.start(canvas, {
      swf: bytes,
      swfAgain: file.again,
      swfUrl: file.url || this.swfBase || location.href,
      name: file.name,
      wasm,
      sigs,
      assets: assetUrl(''),
      size: () => [this._size.view!.w, this._size.view!.h],
      dpr: view.dpr,
      fullscreenElement: this,
      ...playerOptions(this),
      keys: canvas,
      eiTarget: this,
      objectId: this.id || this.getAttribute('name') || '',
      log: (text) => this._log(text),
      onError: (e) => {
        if (turn === this._turn) {
          this._error(e);
        }
      },
    });

    if (turn !== this._turn) {
      player.stop();
      return;
    }

    file.release();
    this.instance = { player, canvas };
    this._size.fit();
    // a size that changed while the player loaded found no one to tell: its stage may still have the old one
    if (this._size.view !== view) {
      player.resize();
    }
  }

  /** A stopped player's WebGL context is gone for good: the next one gets a new canvas. */
  private _freshCanvas() {
    if (this.canvas.dataset.used) {
      const canvas = this.canvas.cloneNode(false) as HTMLCanvasElement;
      canvas.width = PLACEHOLDER.width;
      canvas.height = PLACEHOLDER.height;
      this.canvas.replaceWith(canvas);
      this.canvas = canvas;
    }

    this.canvas.dataset.used = '1';
    return this.canvas;
  }

  destroy() {
    this._supersede();
    this._load = null;
    const running = this.instance;
    this.instance = null;
    this._bars.clear();

    this.shadowRoot!.getElementById(WINDOW_HOST_ID)?.remove();
    try {
      running?.player.stop();
    } catch {
      // it had crashed
    }

    this._set('idle');
    this._hideScreen();
  }

  /** RGBA of a pixel, from the top left; default: the middle one (tests, with ?test=1). */
  async probe(x?: number, y?: number) {
    if (!this.instance) {
      return null;
    }

    const { gl, canvas } = this.instance.player;
    const pixel = new Uint8Array(4);

    gl.bindFramebuffer(gl.READ_FRAMEBUFFER, null);
    gl.readPixels(
      x ?? canvas.width >> 1,
      canvas.height - 1 - (y ?? canvas.height >> 1),
      1,
      1,
      gl.RGBA,
      gl.UNSIGNED_BYTE,
      pixel,
    );
    return Array.from(pixel);
  }
}

/** <reflashed-player> in the markup works too, on pages without any <object> or <embed>. */
export function definePlayer(): void {
  if (!customElements.get(TAG)) {
    customElements.define(TAG, ReflashedPlayer);
    extension?.define(ReflashedPlayer);
  }
}
