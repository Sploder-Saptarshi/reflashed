// <reflashed-player>: one movie. docs/API.md describes what a page may use of it.
//
// ExternalInterface callbacks of the movie become methods of the element. Names of our own that a page need not know
// start with "_", so that they do not meet a movie's.

import { addStyles } from '../common/styles';
import { addUiFonts } from '../common/ui-fonts';
import type { SwfHeader } from '../common/swf-header';
import { isTransparent } from '../common/wmode';
import type { PageCall } from '../player/host/page/commands';
import type { FlashPlayer } from '../player/options';
import { WINDOW_HOST_ID } from '../windows/ids';
import { FlashPluginElement } from './flash-api';
import { Lifecycle } from './lifecycle';
import type { MovieBytes, MovieFile } from './movie/movie-file';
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
import { describe } from './page/flash-markup';
import css from './player-element.css';
import { assetUrl, helperScript, loadGlSignatures, loadPlayerScript, loadWasm } from './runtime';
import { Overlay } from './screen/overlay';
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
  /** More fscommand listeners, and what receives trace(): Ruffle's API (takeover/page/ruffle). */
  _fs?: ((command: string, args: string) => void)[];
  _tracer?: ((text: string) => void) | null;
  /** The movie is transparent though its parameters do not say so. */
  _clear = false;

  _file: MovieFile | null = null;
  /** The parameters before load() added its own. */
  _given?: HtmlParams;

  private _volume: number | null = null;
  private _paused = false;
  private readonly _size: ElementSize;
  private readonly _screen: Overlay;
  private readonly _bars: Letterbox;
  /** Loads and starts the movie. */
  private readonly _life: Lifecycle;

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
    this._life = new Lifecycle(this, {
      screen: this._screen,
      fitSize: () => this._size.fit(),
      setSwfSize: (size) => this._setSwfSize(size),
      addFrame: (frame) => stage.append(frame),
      removeFrame: () => stage.querySelector(':scope > iframe')?.remove(),
      makePlayer: (isCurrent, inTurn, onError) => this._makePlayer(isCurrent, inTurn, onError),
    });
    new ResizeObserver(() => this._size.fit()).observe(this);
  }

  // ---- in the page

  connectedCallback() {
    if (!Reflashed.players.includes(this)) {
      Reflashed.players.push(this);
    }

    this._life.connected(() => {
      this._size.open();
      if (extension || this.option('showLoading') === false) {
        this._screen.hideMovie();
      }
    });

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

      this._life.removed();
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
    } else if (this._life.wasConnected && this.original) {
      void this._reload(value);
    }
  }

  /** As the element it stands for: swfobject and others ask for OBJECT. */
  get nodeName() {
    return this.original ? this.original.nodeName : super.nodeName;
  }

  // ---- its size

  /** The size that the page's style sheets gave the element it stands for. */
  _setPageSize(axis: 'width' | 'height', size: string) {
    this._size.setByPage(axis, size);
  }

  /** Behind the movie while it loads: what its parameters say. */
  _setColor() {
    const color = this.params.bgcolor?.trim() ?? '';
    if (isTransparent(this.params.wmode?.trim())) {
      this._clearBackground();
    } else if (/^#?[0-9a-f]{3,8}$/i.test(color)) {
      this._size.setColor(color.startsWith('#') ? color : '#' + color);
    }
  }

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

  /** The keyboard goes to the movie, as with the plug-in's element. */
  focus(options?: FocusOptions) {
    this.canvas.focus(options);
  }

  blur() {
    this.canvas.blur();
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
    this.dispatchEvent(new CustomEvent('reflashed-state', { detail: { state, message } }));
    if (state === 'running') {
      this.dispatchEvent(new CustomEvent('ready'));
      this.dispatchEvent(new CustomEvent('playing'));
      if (this._paused) {
        this.pause();
      }
    }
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

    // those of a page's <embed> are Flash's or its own
    const attribute = attributeName(name);
    if (
      !this.original &&
      this.hasAttribute(attribute) &&
      !(HTML_PARAMS as readonly string[]).includes(attribute)
    ) {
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

  /** Draws the loading screen anew: the player's download has moved on (runtime.ts). */
  _progress() {
    this._life.progress();
  }

  // ---- calls into the movie

  protected _call(op: number, args?: PageCall) {
    const player = this.instance?.player;
    if (!player || player.stopped) {
      return args?.text ? null : undefined;
    }

    return player.call(op, args);
  }

  protected _callIn(xml: string) {
    const player = this.instance?.player;
    return player && !player.stopped ? player.callFunction(xml) : undefined;
  }

  /** Calls what the movie registered with ExternalInterface.addCallback; element.name(...args) works as well. */
  callExternal(name: string, ...args: unknown[]): unknown {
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
    return this._life.load(source, options) as Promise<this>;
  }

  /** Plays what its own attributes and <param>s say. */
  _playMarkup() {
    const { url, params } = describe(this);
    if (!url) {
      return;
    }

    const absolute = (address: string) => new URL(address, document.baseURI).href;
    this.params = params;
    this._setColor();
    // "." is the movie's own folder, any other relative to the page
    const swfBase = params.base && params.base !== '.' ? absolute(params.base) : undefined;
    this.load(absolute(url), { swfBase }).catch(logError);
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
    return this._life.load(absolute, options).catch(logError);
  }

  // ---- running

  play(): Promise<this> {
    return this._life.play() as Promise<this>;
  }

  /** See ElementParts.makePlayer (lifecycle.ts). */
  private async _makePlayer(
    isCurrent: () => boolean,
    inTurn: (start: () => Promise<void>) => Promise<void>,
    onError: (error: unknown) => void,
  ) {
    const file = this._file!;
    const bytes = await file.read();
    if (!isCurrent()) {
      return;
    }

    const [wasm, sigs] = await Promise.all([loadWasm(), loadGlSignatures(), loadPlayerScript()]);
    if (!isCurrent()) {
      return;
    }

    await inTurn(async () => {
      const canvas = this._freshCanvas();
      if (isTransparent(this.params.wmode)) {
        this._clearBackground();
      }

      const view = this._size.measureForStart();
      const player = await window.ReflashedEngine!.start(canvas, {
        swf: bytes,
        swfAgain: file.again,
        swfUrl: file.url || this.swfBase || location.href,
        name: file.name,
        wasm,
        sigs,
        assets: assetUrl(''),
        helperScript: helperScript(),
        size: () => [this._size.view!.w, this._size.view!.h],
        fullscreenElement: this,
        ...playerOptions(this),
        keys: canvas,
        eiTarget: this,
        objectId: this.getAttribute('name') || this.id,
        onMovie: () => this._runEarly(),
        log: (text) => this._log(text),
        onError,
      });

      if (!isCurrent()) {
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
    });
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
    this._forgetEarly();
    this._life.end();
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
    return [...pixel];
  }
}

/** <reflashed-player> in the markup works too, on pages without any <object> or <embed>. */
export function definePlayer(): void {
  if (!customElements.get(TAG)) {
    addUiFonts();
    customElements.define(TAG, ReflashedPlayer);
    extension?.define(ReflashedPlayer);
  }
}
