// <reflashed-player>: one movie. docs/API.md describes what a page may use of it.
//
// ExternalInterface callbacks of the movie become methods of the element. Names of our own that a page need not know start
// with "_", so that they do not meet a movie's.

import type { PageCall } from '../player/host/commands';
import type { FlashPlayer } from '../player/options';
import { canAutoplay, isUnclickable } from './autoplay';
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
} from './config';
import { FlashPluginElement } from './flash-api';
import { cssSize, HTML_PARAMS, type HtmlParams, isTransparent } from './html-params';
import css from './player-element.css';
import { playerOptions } from './player-options';
import {
  assetUrl,
  type Download,
  isStarting,
  loadGlSignatures,
  loadPlayerScript,
  loadWasm,
  newDownload,
  PROGRESS_INTERVAL_MS,
  startInTurn,
  wasmDownload,
} from './runtime';
import { describeDownload, downloadedPart, drawScreen, formatSize, type ScreenMode } from './screen';
import * as swfHeader from './swf-header';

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

interface Size {
  width: number;
  height: number;
}

interface View {
  w: number;
  h: number;
  dpr: number;
}

/** How far the start of a movie is, for the loading screen. */
interface Loading {
  /** 0 to 1; never goes back. */
  fraction: number;
  movie: Download;
  stage: '' | 'wait' | 'player' | 'start';
}

/** The size until the SWF's header has been read. */
const PLACEHOLDER: Size = { width: 320, height: 240 };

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

/** Adds a style sheet to a shadow root: as an object, since a Content-Security-Policy may forbid <style>. */
function addStyles(root: ShadowRoot, text: string): (text: string) => void {
  try {
    const sheet = new CSSStyleSheet();
    sheet.replaceSync(text);
    root.adoptedStyleSheets = [...root.adoptedStyleSheets, sheet];
    return (changed) => sheet.replaceSync(changed);
  } catch {
    const style = document.createElement('style');
    style.textContent = text;
    root.prepend(style);
    return (changed) => {
      style.textContent = changed;
    };
  }
}

export class ReflashedPlayer extends FlashPluginElement {
  state: PlayerState = 'idle';
  /** The running player. */
  instance: { backend: 'air'; player: FlashPlayer; canvas: HTMLCanvasElement } | null = null;
  swfUrl: string | null = null;
  /** The stage's size in the SWF's header. */
  swfSize: swfHeader.SwfHeader | null = null;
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
  /** More fscommand listeners, and what receives trace(): Ruffle's API (extension/src/page.ts). */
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
  /** Neither the movie nor a screen shows. */
  _isBare = false;

  private _title = '';
  private _volume: number | null = null;
  private _paused = false;
  private _connected = false;
  /** Taken out of the page while it ran. */
  private _gone = false;
  private _view: View | null = null;
  private _load: Loading | null = null;
  private _loading?: Promise<unknown>;
  private _starting?: Promise<this>;
  private _reloads = 0;
  private _hiding = 0;
  private _barsKey = '';

  // the size: which axes the page left open, whether the height follows the width, and what we gave them
  private _autoWidth = false;
  private _autoHeight = false;
  private _keepRatio = false;
  private _own: Size = { width: 0, height: 0 };
  private _setOwnStyles?: (css: string) => void;
  private readonly _onWindowResize = () => this._fit();

  constructor() {
    super();

    const root = this.attachShadow({ mode: 'open' });
    root.innerHTML =
      `<div class="stage"><canvas width="${PLACEHOLDER.width}" height="${PLACEHOLDER.height}" tabindex="0"></canvas></div>` +
      '<div class="ov" hidden></div>';
    addStyles(root, css);

    this.canvas = root.querySelector('canvas')!;
    this.ov = root.querySelector('.ov')!;
    new ResizeObserver(() => this._fit()).observe(this);
  }

  // ---- in the page

  connectedCallback() {
    if (!this._connected) {
      this._connected = true;
      Reflashed.players.push(this);

      // no size given (attribute, style or CSS): the element takes the SWF's once its header is read
      this._autoWidth = !this.style.width && !this.hasAttribute('width') && !this.clientWidth;
      this._autoHeight = !this.style.height && !this.hasAttribute('height') && !this.clientHeight;
      this._ownSize(this._autoWidth ? PLACEHOLDER.width : 0, this._autoHeight ? PLACEHOLDER.height : 0);
      if (extension || this.option('showLoading') === false) {
        this._bare(true);
      }
    }

    if (this._gone) {
      this._gone = false;
      this.play().catch(() => {});
    }

    // zooming the page or moving to another screen changes devicePixelRatio and resizes the window
    addEventListener('resize', this._onWindowResize);
    this._fit();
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
        this.style[name] = size;
        if (name === 'height') {
          this._keepRatio = false;
        }
      }
    } else if (this.original) {
      this._reload(value);
    }
  }

  // ---- the properties of <embed> and <object>: a new address plays another movie

  get width() {
    return this._sizeProperty('width');
  }

  set width(value: string) {
    this.setAttribute('width', value);
  }

  get height() {
    return this._sizeProperty('height');
  }

  set height(value: string) {
    this.setAttribute('height', value);
  }

  private _sizeProperty(name: 'width' | 'height') {
    return this.getAttribute(name) || this.style[name].replace(/px$/, '') || String(this._own[name] || '');
  }

  get src() {
    return this.getAttribute('src') || this.swfUrl || '';
  }

  set src(value: string) {
    this.setAttribute('src', value);
  }

  get data() {
    return this.getAttribute('data') || this.swfUrl || '';
  }

  set data(value: string) {
    this.setAttribute('data', value);
  }

  get movie() {
    return this.swfUrl || '';
  }

  set movie(value: string) {
    this._reload(value);
  }

  get Movie() {
    return this.movie;
  }

  set Movie(value: string) {
    this._reload(value);
  }

  // ---- its size

  /**
   * The size where the page gives none. It is a :host rule, not the element's own style, so that whatever the page sets,
   * now or later, wins: pages add the player, call load() and give it a size after that.
   */
  _ownSize(width = 0, height = 0) {
    this._own = { width: width || this._own.width, height: height || this._own.height };

    const rules = [
      this._own.width && `width:${this._own.width}px`,
      this._own.height && `height:${this._own.height}px`,
      (this._isBare || this._clear) && 'background:none',
    ];

    this._setOwnStyles ??= addStyles(this.shadowRoot!, '');
    this._setOwnStyles(`:host{${rules.filter(Boolean).join(';')}}`);
  }

  /** Whether the size on this axis is the one we gave. */
  private _isOwnSize(axis: 'width' | 'height') {
    return !this.style[axis] && Math.abs(parseFloat(getComputedStyle(this)[axis]) - this._own[axis]) < 0.5;
  }

  /** The SWF's header is read: the axes the page left open take its size; the height alone, its shape. */
  private _setSwfSize(size: swfHeader.SwfHeader | null) {
    this.swfSize = size;
    if (!size) {
      return;
    }

    this.dispatchEvent(new CustomEvent('loadedmetadata', { detail: size }));
    this.dispatchEvent(new CustomEvent('loadeddata'));

    const width = this._autoWidth && this._isOwnSize('width');
    const height = this._autoHeight && this._isOwnSize('height');

    this._autoWidth = this._autoHeight = false;
    if (width || height) {
      this._ownSize(width ? size.w : 0, width && height ? size.h : 0);
    }

    this._keepRatio = height && !width;
    this._fit();
  }

  /** The element's size in CSS pixels, or null while it has none. The canvas fills it; Flash does the scaling. */
  private _measure(): View | null {
    const width = this.clientWidth;
    if (!width) {
      return null;
    }

    const ratio = this.swfSize ? this.swfSize.h / this.swfSize.w : PLACEHOLDER.height / PLACEHOLDER.width;
    const fitting = Math.max(1, Math.round(width * ratio));
    if (this._keepRatio) {
      this._ownSize(0, fitting);
    }

    let height = this.clientHeight;
    // height:% in a parent without a height, or only a width given
    if (height < 8) {
      height = fitting;
      if (this.style.height !== height + 'px') {
        this.style.height = height + 'px';
      }
    }

    this.canvas.style.width = '';
    this.canvas.style.height = '';
    return { w: width, h: height, dpr: window.devicePixelRatio || 1 };
  }

  private _fit() {
    const view = this._measure();
    const before = this._view;
    if (!view || (before && before.w === view.w && before.h === view.h && before.dpr === view.dpr)) {
      return;
    }

    this._view = view;
    this.instance?.player.resize();
    this.dispatchEvent(new CustomEvent('reflashed-resize', { detail: view }));
  }

  /**
   * letterbox 'on': black over what lies outside the stage. As Ruffle, only while the movie is shown whole and in the
   * middle: one that sets another scale mode or alignment fills the page's room itself.
   */
  _letterbox() {
    const exports = this.instance?.player.exports;
    const view = this._view;
    const swf = this.swfSize;

    let x = 0;
    let y = 0;
    if (exports && view && swf && !(exports.air_page_scale() & 255) && !isTransparent(this.params)) {
      const scale = Math.min(view.w / swf.w, view.h / swf.h);
      x = Math.max(0, (view.w - swf.w * scale) / 2);
      y = Math.max(0, (view.h - swf.h * scale) / 2);
    }

    const key = x.toFixed(2) + ' ' + y.toFixed(2);
    if (key === this._barsKey) {
      return;
    }

    this._barsKey = key;
    const stage = this.shadowRoot!.querySelector('.stage')!;
    stage.querySelectorAll('.bar').forEach((bar) => bar.remove());

    const sides = x > 0.5 ? ['left', 'right'] : y > 0.5 ? ['top', 'bottom'] : [];
    for (const side of sides) {
      const bar = document.createElement('div');
      const extent = x > 0.5 ? `top:0;bottom:0;width:${x}px` : `left:0;right:0;height:${y}px`;
      bar.className = 'bar';
      bar.style.cssText = `position:absolute;background:#000;pointer-events:none;${extent};${side}:0`;
      stage.append(bar);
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
    this._overlay('err', 'Flash content failed to load: ' + message);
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
      return visitors as ReflashedConfig[K];
    }

    const own = this.config?.[name];
    if (own !== undefined) {
      return own as ReflashedConfig[K];
    }

    const attribute = attributeName(name);
    if (this.hasAttribute(attribute) && !(HTML_PARAMS as readonly string[]).includes(attribute)) {
      return attributeValue(this.getAttribute(attribute)!) as ReflashedConfig[K];
    }

    return config()[name];
  }

  // ---- the screen over the movie

  /** The movie and the screens hidden: only the page, and the colour it gives the player, until the first frame. */
  private _bare(on: boolean) {
    if (this._isBare === on) {
      return;
    }

    this._isBare = on;
    this.shadowRoot!.querySelector<HTMLElement>('.stage')!.style.opacity = on ? '0' : '';
    this._ownSize();
  }

  /** Shows a screen; null: the movie. */
  _overlay(mode: ScreenMode | null, title = '', detail = '', fraction = 0) {
    cancelAnimationFrame(this._hiding);
    if (mode) {
      this._bare(false);
      drawScreen(this.ov, mode, title, detail, fraction);
      return;
    }

    if (this.ov.hidden && !this._isBare) {
      return;
    }

    // until the movie's first frame. No fade: that frame can block the page for a second, and a fade begun before it
    // shows the screen a second time after it
    this.ov.classList.add('out');
    const hide = () => {
      const player = this.instance?.player;
      if (player?.running && !player.frames) {
        this._hiding = requestAnimationFrame(hide);
      } else {
        this.ov.hidden = true;
        this._bare(false);
      }
    };

    hide();
  }

  /**
   * Where the start is, by what has come in: 30 % the movie, 55 % the player (once a page), the rest its start. Also as an
   * event, for pages that draw their own screen.
   */
  _progress(stage?: Loading['stage']) {
    const load = this._load;
    if (!load || this.state === 'ready') {
      return;
    }

    load.stage = stage || load.stage;

    const { movie } = load;
    const name = this._title || 'the movie';
    let message = 'Preparing the player';
    let download: Download | null = null;

    if (load.stage === 'wait') {
      message = 'Waiting for another movie';
    } else if (load.stage === 'start') {
      message = 'Starting ' + name;
    } else if (!movie.done) {
      message = 'Downloading ' + name;
      download = movie;
    } else if (!wasmDownload.done && wasmDownload.loaded && downloadedPart(wasmDownload) < 1) {
      message = 'Downloading the player';
      download = wasmDownload;
    }

    const fraction =
      load.stage === 'start' ? 0.9 : 0.3 * downloadedPart(movie) + 0.55 * downloadedPart(wasmDownload);
    load.fraction = Math.max(load.fraction, fraction);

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
      cancelAnimationFrame(this._hiding);
      this.ov.hidden = true;
      this._bare(true);
    } else {
      this._overlay('load', message, download ? describeDownload(download) : '', load.fraction);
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

    await this._collectParams(options);
    this._fit();
    if (!isBytes(source) && (await extension?.frame(this, new URL(source, location.href).href))) {
      return this;
    }

    try {
      this._set('loading', 'runtime');
      const movie = newDownload();
      this._load = { fraction: 0, movie, stage: '' };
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

      this._again = canLoadAgain ? this._rewrite(this.swfUrl!) : null;
      this._setSwfSize(await swfHeader.parse(bytes));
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

  /** The HTML parameters: from the markup, this element's attributes, its config, the page's config, load()'s own. */
  private async _collectParams(options: LoadOptions) {
    this._given ??= { ...this.params };
    for (const name of HTML_PARAMS) {
      if (!(name in this.params) && name !== 'align' && this.hasAttribute(name)) {
        this.params[name] = this.getAttribute(name)!;
      }
    }

    // the visitor's settings
    await extension?.ready;

    if (options.config) {
      this.config = { ...this.config, ...options.config };
    }

    for (const settings of [this.config, config()]) {
      const isOwn = settings === this.config;
      for (const [option, value] of Object.entries(settings)) {
        const name = option.toLowerCase() as keyof HtmlParams;
        if (!HTML_PARAMS.includes(name) || name === 'align' || value === null || value === undefined) {
          continue;
        }

        if (isOwn || !(name in this.params)) {
          this.params[name] = value as string;
        }
      }
    }

    Object.assign(this.params, options.params);

    const flashVars: unknown = this.params.flashvars;
    if (flashVars && typeof flashVars === 'object') {
      this.params.flashvars = new URLSearchParams(flashVars as Record<string, string>).toString();
    }

    this.swfBase = options.swfBase || this.swfBase;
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

    const file = url.pathname.split('/').pop() || 'movie.swf';
    this._name = file.replace(/[^\w.-]/g, '_');
    if (!/\.swf$/i.test(this._name)) {
      this._name += '.swf';
    }

    try {
      this._title = decodeURIComponent(url.pathname.split('/').pop()!) || this._name;
    } catch {
      this._title = this._name;
    }

    // Flash gives a movie the variables of its address too (loaderInfo.parameters)
    const query = url.search.slice(1);
    if (query && !/(^|&)flashvars=/.test(query)) {
      this.params.flashvars = this.params.flashvars ? this.params.flashvars + '&' + query : query;
    }

    this._set('loading', 'swf');
    this._progress();

    const address = this._rewrite(url.href);
    const response = await this._fetch(address);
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

    return this._readBody(response, progress);
  }

  /** Reads into one array: two copies of a big movie are a lot. */
  private async _readBody(response: Response, progress: Download): Promise<Uint8Array> {
    const compressed = response.headers.get('content-encoding');
    if (!compressed) {
      progress.total = +(response.headers.get('content-length') ?? 0) || 0;
    }

    const reader = response.body!.getReader();
    let bytes = new Uint8Array(progress.total || 65536);
    let length = 0;
    let shownAt = 0;

    for (;;) {
      const { done, value } = await reader.read();
      if (done) {
        break;
      }

      if (length + value.length > bytes.length) {
        const larger = new Uint8Array(Math.max(2 * bytes.length, length + value.length));
        larger.set(bytes.subarray(0, length));
        bytes = larger;
      }

      bytes.set(value, length);
      length += value.length;
      progress.loaded = length;
      if (performance.now() - shownAt > PROGRESS_INTERVAL_MS) {
        shownAt = performance.now();
        this._progress();
      }
    }

    return length === bytes.length ? bytes : bytes.slice(0, length);
  }

  private async _waitForClick(size: number) {
    this._set('ready', 'click to play');

    const swf = this.swfSize;
    const facts = ['Click to play', formatSize(size), swf && `${swf.w} × ${swf.h}`];
    this._overlay('play', this._title || this._name, facts.filter(Boolean).join(' · '));
    await new Promise((resolve) => this.ov.addEventListener('click', resolve, { once: true }));
  }

  /** Requests of ours go through the option `fetch`, the extension or the browser. */
  private _fetch(url: string) {
    const own = this.option('fetch');
    if (typeof own === 'function') {
      return own(url);
    }

    return extension ? extension.fetch(url) : fetch(url);
  }

  /** Where a request really goes: the options `urlRewrites` and `upgradeToHttps`. */
  _rewrite(url: string): string {
    const rewrites = this.option('urlRewrites');
    if (typeof rewrites === 'function') {
      url = rewrites(url) || url;
    } else if (Array.isArray(rewrites)) {
      const rule = rewrites.find(([from]) =>
        typeof from === 'string' ? url.includes(from) : from.test(url),
      );

      if (rule) {
        url = url.replace(rule[0], rule[1]);
      }
    }

    const upgrade =
      location.protocol === 'https:' &&
      /^http:/i.test(url) &&
      this.option('upgradeToHttps') !== false &&
      !/^http:\/\/(localhost|127\.0\.0\.1|\[::1\])[:/]/i.test(url);

    return upgrade ? 'https:' + url.slice(5) : url;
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
    this._load ??= { fraction: 0, movie: { ...newDownload(), done: true }, stage: '' };
    this._progress(isStarting() ? 'wait' : 'player');

    this._starting = startInTurn(async () => {
      try {
        this._progress('player');
        await this._start();
        this._load = null;
        this._overlay(null);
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

    const view = this._measure() ?? {
      w: PLACEHOLDER.width,
      h: PLACEHOLDER.height,
      dpr: window.devicePixelRatio || 1,
    };
    this._view = view;

    const [wasm, sigs] = await Promise.all([loadWasm(), loadGlSignatures()]);
    this._progress('start');

    const { params } = this;
    const query = new URLSearchParams(location.search);

    const player = await window.AIRPlayer!.start(canvas, {
      swf: bytes,
      swfAgain: this._again,
      swfUrl: this.swfUrl || this.swfBase || location.href,
      name: this._name,
      wasm,
      sigs,
      assets: assetUrl(''),
      size: () => [(this._view ?? view).w, (this._view ?? view).h],
      dpr: view.dpr,
      flashVars: params.flashvars || '',
      allowScriptAccess: params.allowscriptaccess,
      allowNetworking: params.allownetworking,
      allowFullScreen: params.allowfullscreen,
      allowFullScreenInteractive: params.allowfullscreeninteractive,
      fullscreenElement: this,
      quality: params.quality ? String(params.quality).toLowerCase() : undefined,
      ...playerOptions(this),
      params: {
        scale: params.scale,
        salign: params.salign,
        bgcolor: params.bgcolor,
        menu: params.menu,
        wmode: params.wmode,
        base: params.base,
        play: params.play,
        loop: params.loop,
        forceScale: this.option('forceScale') === true,
        forceAlign: this.option('forceAlign') === true,
      },
      baseUrl: this.option('baseUrl') || document.baseURI,
      volume: this.volume,
      jit: this.option('jit') !== false && query.get('jit') !== '0',
      hwVideo: query.get('hwvideo') === '0' ? false : query.get('hwvideo') || this.option('hwVideo'),
      test: query.has('test'),
      asTrace: !!this.option('trace') || !!this._tracer || query.has('astrace'),
      keys: canvas,
      eiTarget: this,
      objectId: this.id || this.getAttribute('name') || '',
      log: (text) => this._log(text),
      verbose: config().verbose,
      onError: (e) => this._error(e),
    });

    if (this._again && bytes.length > KEEP_BYTES) {
      this._bytes = null;
    }

    this.instance = { backend: 'air', player, canvas };
    this._fit();
  }

  private async _loadAgain() {
    const response = await this._fetch(this._again!);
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
    if (this._barsKey) {
      this._letterbox();
    }

    this.shadowRoot!.getElementById('flash-settings-host')?.remove();
    try {
      running?.player.stop();
    } catch {
      // it had crashed
    }

    this._set('idle');
    this._overlay(null);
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
