// <reflashed-player>: one movie. docs/API.md describes what a page may use of it.
//
// ExternalInterface callbacks of the movie become methods of the element. Names of our own that a page need not know start
// with "_", so that they do not meet a movie's.

import { addStyles } from '../common/styles';
import type { PageCall } from '../player/host/page/commands';
import type { FlashPlayer } from '../player/options';
import { canAutoplay, isUnclickable } from './autoplay';
import { FlashPluginElement } from './flash-api';
import { movieNames, readBody, request, rewriteAddress } from './movie/request';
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
import { cssSize, HTML_PARAMS, type HtmlParams, isTransparent } from './options/html-params';
import { playerOptions } from './options/player-options';
import css from './player-element.css';
import {
  assetUrl,
  type Download,
  isStarting,
  loadGlSignatures,
  loadPlayerScript,
  loadWasm,
  startInTurn,
} from './runtime';
import { advance, describeLoading, type Loading, type LoadingStage, newLoading } from './screen/loading';
import { Overlay } from './screen/overlay';
import { describeDownload, formatSize } from './screen/start-screen';
import { ElementSize, PLACEHOLDER, type View } from './size/element-size';
import { Letterbox } from './size/letterbox';

export type PlayerState = 'idle' | 'loading' | 'ready' | 'starting' | 'running' | 'error';

/** The bytes of a movie; `url`: where they came from (loaderInfo.url, the SharedObjects' folder). */
export interface MovieBytes {
  bytes: Uint8Array;
  name?: string;
  url?: string;
}

export interface LoadOptions {
  config?: Partial<ReflashedConfig>;
  params?: HtmlParams;
  /** What `base` is relative to. */
  swfBase?: string;
}

/** A bigger movie is dropped once the player has read it, and loaded again when needed. */
const KEEP_BYTES = 1 << 20;

const READY_STATES: Record<PlayerState, number> = {
  idle: 0,
  loading: 1,
  ready: 2,
  starting: 3,
  running: 4,
  error: -1,
};

const isBytes = (source: string | MovieBytes): source is MovieBytes =>
  typeof source === 'object' && !!source.bytes;

export class ReflashedPlayer extends FlashPluginElement {
  state: PlayerState = 'idle';
  /** The running player. */
  instance: { backend: 'air'; player: FlashPlayer; canvas: HTMLCanvasElement } | null = null;
  swfUrl: string | null = null;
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

  _bytes: Uint8Array | null = null;
  _name = '';
  /** Where the bytes can be had again. */
  _again: string | null = null;
  /** The parameters before load() added its own. */
  _given?: HtmlParams;

  private _title = '';
  private _volume: number | null = null;
  private _paused = false;
  private _connected = false;
  /** Taken out of the page while it ran. */
  private _gone = false;
  private _load: Loading | null = null;
  private _loading?: Promise<unknown>;
  private _starting?: Promise<this>;
  private _reloads = 0;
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
    if (!this._connected) {
      this._connected = true;
      Reflashed.players.push(this);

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

  /** Taken out of the page the movie stops, as in Flash, unless it was only moved; put back later, it starts again. */
  disconnectedCallback() {
    removeEventListener('resize', this._onWindowResize);
    setTimeout(() => {
      if (!this.isConnected && this.instance) {
        this._gone = true;
        this.destroy();
      }
    });
  }

  static get observedAttributes() {
    return ['width', 'height', 'src', 'data'];
  }

  attributeChangedCallback(name: string, before: string | null, value: string | null) {
    if (!this._connected || before === value || value === null) {
      return;
    }

    if (name === 'width' || name === 'height') {
      const size = cssSize(value);
      if (size) {
        this._size.setByPage(name, size);
      }
    } else if (this.original) {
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

    if (exports && view && swf && !(exports.reflashed_page_scale() & 255) && !isTransparent(this.params)) {
      this._bars.draw(view, swf);
    } else {
      this._bars.clear();
    }
  }

  // ---- state and events

  get readyState() {
    return READY_STATES[this.state] ?? 0;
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
    this._screen.show('err', 'Flash content failed to load: ' + message);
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

  /** An option: the visitor's, this player's config, its attribute, or the page's config. */
  option<K extends keyof ReflashedConfig & string>(name: K): ReflashedConfig[K] {
    const visitors = visitorOptions()[name];
    if (visitors !== undefined) {
      return visitors;
    }

    const own = this.config?.[name];
    if (own !== undefined) {
      return own;
    }

    const attribute = attributeName(name);
    if (this.hasAttribute(attribute) && !(HTML_PARAMS as readonly string[]).includes(attribute)) {
      return attributeValue(this.getAttribute(attribute)!);
    }

    return config()[name];
  }

  // ---- the screen over the movie

  /** The movie shows, from its first frame on. */
  _hideScreen() {
    this._screen.showMovie(() => this.instance?.player);
  }

  /**
   * Where the start is, by what has come in: 30 % the movie, 55 % the player (once a page), the rest its start. Also as an
   * event, for pages that draw their own screen.
   */
  _progress(stage?: LoadingStage) {
    const load = this._load;
    if (!load || this.state === 'ready') {
      return;
    }

    load.stage = stage || load.stage;

    advance(load);
    const [message, download] = describeLoading(load, this._title || 'the movie');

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
      this._screen.show('load', message, download ? describeDownload(download) : '', load.fraction);
    }
  }

  // ---- calls into the movie

  protected get _hasMovie() {
    return !!this.instance;
  }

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
    return this._open(source, options);
  }

  /** load(), also where Ruffle's API has put its own load() in the place of ours. */
  _open(source: string | MovieBytes, options?: LoadOptions): Promise<this> {
    const loaded = this._loadMovie(source, options);
    // for _reload(): the load has come to its end or waits for a click
    const waiting = new Promise<void>((resolve) => {
      const check = () => {
        if (this.state === 'ready') {
          finish();
        }
      };

      const finish = () => {
        this.removeEventListener('reflashed-state', check);
        resolve();
      };

      this.addEventListener('reflashed-state', check);
      loaded.then(finish, finish);
    });

    this._loading = Promise.race([loaded, waiting]);
    this._loading.catch(() => {});
    return loaded;
  }

  /** Plays another movie in place of this one, with the parameters the page gave the first. */
  async _reload(source: string | MovieBytes, options?: LoadOptions) {
    const turn = ++this._reloads;
    await this._loading?.catch(() => {});
    if (turn !== this._reloads) {
      return;
    }

    if (this.instance) {
      this.destroy();
    }

    this.params = { ...this._given };
    if (!this.params.base) {
      this.swfBase = undefined;
    }

    this._set('idle');
    const absolute = typeof source === 'string' ? new URL(source, document.baseURI).href : source;
    return this._open(absolute, options).catch(logError);
  }

  private async _loadMovie(source: string | MovieBytes, options: LoadOptions = {}): Promise<this> {
    if (this.state === 'running' || this.state === 'starting') {
      throw new Error('player already running (destroy() first)');
    }

    this._given ??= { ...this.params };
    if (options.config) {
      this.config = { ...this.config, ...options.config };
    }

    await collectParams(this, options.params);
    this.swfBase = options.swfBase || this.swfBase;
    this._size.fit();
    try {
      if (!isBytes(source) && (await extension?.frame(this, new URL(source, location.href).href))) {
        return this;
      }

      this._set('loading', 'runtime');
      this._load = newLoading();
      const { movie } = this._load;
      this._title = isBytes(source) ? source.name || '' : '';

      // the player comes in beside the movie
      if (this._mayStart()) {
        loadWasm().catch(() => {});
      }

      const script = loadPlayerScript();
      script.catch(() => {});

      let bytes: Uint8Array;
      if (isBytes(source)) {
        bytes = source.bytes;
        this._name = source.name || 'movie.swf';
        this.swfUrl = source.url ? new URL(source.url, location.href).href : null;
      } else {
        bytes = await this._download(new URL(source, location.href), movie);
      }

      movie.done = true;
      movie.loaded = bytes.length;
      this._progress();

      const canLoadAgain =
        !isBytes(source) &&
        !extension &&
        typeof this.option('fetch') !== 'function' &&
        /^https?:/.test(this.swfUrl!);

      this._again = canLoadAgain ? rewriteAddress(this, this.swfUrl!) : null;
      this._setSwfSize(await parseHeader(bytes));
      this.swfBase ||= this.params.base
        ? new URL(this.params.base, this.swfUrl || location.href).href.replace(/\/?$/, '/')
        : this.swfUrl || location.href;

      await script;
      this._bytes = bytes;
      if (!this._mayStart()) {
        await this._waitForClick(bytes.length);
      }

      return await this.play();
    } catch (e) {
      this._error(e);
      throw e;
    }
  }

  private _mayStart() {
    const autoplay = this.option('autoplay');
    return (
      autoplay === 'on' ||
      autoplay === true ||
      (autoplay === 'auto' && (canAutoplay() || isUnclickable(this)))
    );
  }

  private async _download(url: URL, progress: Download): Promise<Uint8Array> {
    this.swfUrl = url.href;

    const { name, title } = movieNames(url);
    this._name = name;
    this._title = title;

    // Flash gives a movie the variables of its address too (loaderInfo.parameters)
    const query = url.search.slice(1);
    if (query && !/(^|&)flashvars=/.test(query)) {
      this.params.flashvars = this.params.flashvars ? this.params.flashvars + '&' + query : query;
    }

    this._set('loading', 'swf');
    this._progress();

    const address = rewriteAddress(this, url.href);
    const response = await request(this, address);
    if (!response.ok) {
      throw new Error(url.pathname + ': HTTP ' + response.status);
    }

    // a page that serves its files itself says where they are from
    const withoutProtocol = (u: string) => u.replace(/^\w+:/, '');
    if (
      extension?.hooked() &&
      /^https?:/.test(response.url) &&
      withoutProtocol(response.url) !== withoutProtocol(address)
    ) {
      this.swfUrl = response.url;
    }

    return readBody(response, progress, () => this._progress());
  }

  private async _waitForClick(size: number) {
    this._set('ready', 'click to play');

    const swf = this.swfSize;
    const facts = ['Click to play', formatSize(size), swf && `${swf.w} × ${swf.h}`];
    this._screen.show('play', this._title || this._name, facts.filter(Boolean).join(' · '));
    await new Promise((resolve) => this.ov.addEventListener('click', resolve, { once: true }));
  }

  // ---- running

  async play(): Promise<this> {
    if (this.state === 'running') {
      return this;
    }

    if (this.state === 'starting') {
      return this._starting!;
    }

    if (!this._bytes && !this._again) {
      throw new Error('nothing loaded');
    }

    this._set('starting');
    if (!this._load) {
      this._load = newLoading();
      this._load.movie.done = true;
    }

    this._progress(isStarting() ? 'wait' : 'player');

    this._starting = startInTurn(async () => {
      try {
        this._progress('player');
        await this._start();
        this._load = null;
        this._hideScreen();
        this._set('running', this._name);
        if (this._connected && !this.isConnected) {
          this.disconnectedCallback();
        }

        return this;
      } catch (e) {
        this._error(e);
        throw e;
      }
    });
    this._loading = this._starting;
    return this._starting;
  }

  private async _start() {
    const bytes = this._bytes ?? (await this._loadAgain());
    const canvas = this._freshCanvas();
    if (isTransparent(this.params)) {
      this.style.background = 'transparent';
    }

    const view = this._size.measureForStart();
    const [wasm, sigs] = await Promise.all([loadWasm(), loadGlSignatures()]);
    this._progress('start');

    const player = await window.ReflashedEngine!.start(canvas, {
      swf: bytes,
      swfAgain: this._again,
      swfUrl: this.swfUrl || this.swfBase || location.href,
      name: this._name,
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
      onError: (e) => this._error(e),
    });

    if (this._again && bytes.length > KEEP_BYTES) {
      this._bytes = null;
    }

    this.instance = { backend: 'air', player, canvas };
    this._size.fit();
  }

  private async _loadAgain() {
    const response = await request(this, this._again!);
    if (!response.ok) {
      throw new Error(this._again + ': HTTP ' + response.status);
    }

    return new Uint8Array(await response.arrayBuffer());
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
    const running = this.instance;
    this.instance = null;
    this._bars.clear();

    this.shadowRoot!.getElementById('flash-settings-host')?.remove();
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
