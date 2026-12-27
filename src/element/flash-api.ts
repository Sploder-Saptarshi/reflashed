// The Flash plug-in's own methods, and the properties of its <object> or <embed>, on the element that stands for them.
// Frames count from 0; targets are "/" or "/clip/clip". Expected answers are those of Adobe's plug-in for browsers.

import type { SwfHeader } from '../common/swf-header';
import { CALL_ERROR } from '../common/flash-types';
import type { PlayerState } from './player-element';
import type { PageCall } from '../player/host/page/commands';

/** The numbers of the calls in native/platform/page/page_methods.c. */
const Op = {
  GetVariable: 1,
  SetVariable: 2,
  GotoFrame: 3,
  Play: 4,
  StopPlay: 5,
  IsPlaying: 6,
  TotalFrames: 7,
  Zoom: 8,
  Pan: 9,
  SetZoomRect: 10,
  LoadMovie: 11,
  TCurrentFrame: 20,
  TCurrentLabel: 21,
  TGotoFrame: 22,
  TGotoLabel: 23,
  TPlay: 24,
  TStopPlay: 25,
  TGetProperty: 26,
  TSetProperty: 27,
  TCallLabel: 28,
  TCallFrame: 29,
} as const;

export abstract class FlashPluginElement extends HTMLElement {
  /** Calls the running movie; undefined (or null for a text) without one. */
  protected abstract _call(op: number, args?: PageCall): unknown;
  /** Passes the movie a request as ExternalInterface's XML; undefined without an answer. */
  protected abstract _callIn(xml: string): string | undefined;
  /** The size where the page gives none. */
  protected abstract get _defaultSize(): { width: number; height: number };
  /** The movie's address. */
  abstract get swfUrl(): string | null;
  abstract state: PlayerState;
  abstract get metadata(): SwfHeader | null;
  /** Plays another movie in place of this one. */
  abstract _reload(address: string): Promise<unknown>;

  // ---- properties: a new address plays another movie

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
    return (
      this.getAttribute(name) || this.style[name].replace(/px$/, '') || String(this._defaultSize[name] || '')
    );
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
    void this._reload(value);
  }

  get Movie() {
    return this.movie;
  }

  set Movie(value: string) {
    void this._reload(value);
  }

  // ---- methods

  /**
   * What the page asked for before the movie took calls. The plug-in was there as soon as its element was, so pages
   * call SetVariable() right away; our player has to load first. The last call of each kind.
   */
  private _early = new Map<string, [op: number, args?: PageCall]>();

  /** A call without an answer: now, or as soon as the movie is there. */
  private _command(op: number, args?: PageCall) {
    if (this._hasMovie()) {
      this._call(op, args);
      return;
    }

    const key = op + ' ' + (args?.a ?? '');
    this._early.delete(key);
    this._early.set(key, [op, args]);
  }

  private _hasMovie() {
    return (this._call(Op.TotalFrames) as number) > 0;
  }

  /** True once the movie has had what waited for it. */
  _runEarly(): boolean {
    if (!this._hasMovie()) {
      return false;
    }

    const calls = [...this._early.values()];
    this._early.clear();
    for (const [op, args] of calls) {
      this._call(op, args);
    }

    return true;
  }

  /**
   * The variables that the page has set already, as FlashVars: an ActionScript 1 or 2 movie has them in its first frame
   * then, as with the plug-in. Those of clips wait until the clips are there.
   */
  _earlyVariables(): string {
    if (this.metadata?.isActionScript3 !== false) {
      return '';
    }

    const variables: string[] = [];
    for (const [key, [op, args]] of [...this._early]) {
      const name = op === Op.SetVariable && /^(?:_root\.|_level0\.|\/:?)?([^.:/]+)$/.exec(args!.a!)?.[1];
      if (name) {
        this._early.delete(key);
        variables.push(encodeURIComponent(name) + '=' + encodeURIComponent(args!.b!));
      }
    }

    return variables.join('&');
  }

  _forgetEarly() {
    this._early.clear();
  }

  GetVariable(name: string) {
    const early = this._early.get(Op.SetVariable + ' ' + name);
    if (early) {
      return early[1]!.b;
    }

    return this._call(Op.GetVariable, { a: String(name), text: true });
  }

  SetVariable(name: string, value: unknown) {
    this._command(Op.SetVariable, { a: String(name), b: String(value) });
  }

  CurrentFrame() {
    return this.TCurrentFrame('/');
  }

  Forward() {
    this.GotoFrame((this.CurrentFrame() as number) + 1);
  }

  Back() {
    this.GotoFrame((this.CurrentFrame() as number) - 1);
  }

  /** A function that the movie registered with ExternalInterface, called with XML: see external-interface.ts. */
  CallFunction(request: string) {
    if (!arguments.length) {
      throw new Error(CALL_ERROR);
    }

    return this._callIn(String(request));
  }

  GotoFrame(frame: number) {
    this._command(Op.GotoFrame, { n: frame });
  }

  IsPlaying() {
    return this._call(Op.IsPlaying) !== 0;
  }

  LoadMovie(layer: number, url: string) {
    this._command(Op.LoadMovie, { a: String(url), b: '_level' + (layer | 0) });
  }

  /** `mode` 0: pixels, 1: percent. */
  Pan(x: number, y: number, mode: number) {
    this._command(Op.Pan, { n: mode, v: [x, y] });
  }

  /**
   * 100 once the movie takes calls; also while it waits for a click: a page may cover it until then, and with it what
   * the visitor is to click.
   */
  PercentLoaded() {
    return this._hasMovie() || this.state === 'ready' ? 100 : 0;
  }

  Play() {
    this._command(Op.Play);
  }

  Rewind() {
    this._command(Op.GotoFrame, { n: 0 });
    this._command(Op.StopPlay);
  }

  /** In twips. */
  SetZoomRect(left: number, top: number, right: number, bottom: number) {
    this._command(Op.SetZoomRect, { v: [left, top, right, bottom] });
  }

  StopPlay() {
    this._command(Op.StopPlay);
  }

  Stop() {
    this._command(Op.StopPlay);
  }

  TotalFrames() {
    return Math.max(0, (this._call(Op.TotalFrames) as number) || 0);
  }

  /** 0: the whole movie again. */
  Zoom(percent: number) {
    this._command(Op.Zoom, { n: percent });
  }

  TCallFrame(target: string, frame: number) {
    this._command(Op.TCallFrame, { a: String(target), n: frame });
  }

  TCallLabel(target: string, label: string) {
    this._command(Op.TCallLabel, { a: String(target), b: String(label) });
  }

  TCurrentFrame(target: string) {
    return this._call(Op.TCurrentFrame, { a: String(target) }) ?? -1;
  }

  TCurrentLabel(target: string) {
    return this._call(Op.TCurrentLabel, { a: String(target), text: true }) ?? '';
  }

  TGetProperty(target: string, property: number) {
    return this._call(Op.TGetProperty, { a: String(target), n: property, text: true }) ?? undefined;
  }

  TGetPropertyAsNumber(target: string, property: number) {
    const text = this.TGetProperty(target, property);
    return text === undefined ? undefined : +(text as string);
  }

  TGotoFrame(target: string, frame: number) {
    this._command(Op.TGotoFrame, { a: String(target), n: frame });
  }

  TGotoLabel(target: string, label: string) {
    this._command(Op.TGotoLabel, { a: String(target), b: String(label) });
  }

  TPlay(target: string) {
    this._command(Op.TPlay, { a: String(target) });
  }

  TSetProperty(target: string, property: number, value: unknown) {
    this._command(Op.TSetProperty, { a: String(target), n: property, b: String(value) });
  }

  TStopPlay(target: string) {
    this._command(Op.TStopPlay, { a: String(target) });
  }
}
