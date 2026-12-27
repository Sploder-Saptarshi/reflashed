// The Flash plug-in's own methods, and the properties of its <object> or <embed>, on the element that stands for them.
// The methods do nothing before the movie runs. Frames count from 0; targets are "/" or "/clip/clip".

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
  /** The size where the page gives none. */
  protected abstract get _defaultSize(): { width: number; height: number };
  /** The movie's address. */
  abstract get swfUrl(): string | null;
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

  GetVariable(name: string) {
    return this._call(Op.GetVariable, { a: String(name), text: true });
  }

  SetVariable(name: string, value: unknown) {
    this._call(Op.SetVariable, { a: String(name), b: String(value) });
  }

  GotoFrame(frame: number) {
    this._call(Op.GotoFrame, { n: frame });
  }

  IsPlaying() {
    return this._call(Op.IsPlaying) === 1;
  }

  LoadMovie(layer: number, url: string) {
    this._call(Op.LoadMovie, { a: String(url), b: '_level' + (layer | 0) });
  }

  /** `mode` 0: pixels, 1: percent. */
  Pan(x: number, y: number, mode: number) {
    this._call(Op.Pan, { n: mode, v: [x, y] });
  }

  /** 100 once the movie takes calls: pages wait for that, since what they call before is lost, as with the plug-in. */
  PercentLoaded() {
    return (this._call(Op.TotalFrames) as number) > 0 ? 100 : 0;
  }

  Play() {
    this._call(Op.Play);
  }

  Rewind() {
    this._call(Op.GotoFrame, { n: 0 });
    this._call(Op.StopPlay);
  }

  /** In twips. */
  SetZoomRect(left: number, top: number, right: number, bottom: number) {
    this._call(Op.SetZoomRect, { v: [left, top, right, bottom] });
  }

  StopPlay() {
    this._call(Op.StopPlay);
  }

  Stop() {
    this._call(Op.StopPlay);
  }

  TotalFrames() {
    return this._call(Op.TotalFrames);
  }

  /** 0: the whole movie again. */
  Zoom(percent: number) {
    this._call(Op.Zoom, { n: percent });
  }

  TCallFrame(target: string, frame: number) {
    this._call(Op.TCallFrame, { a: String(target), n: frame });
  }

  TCallLabel(target: string, label: string) {
    this._call(Op.TCallLabel, { a: String(target), b: String(label) });
  }

  TCurrentFrame(target: string) {
    return this._call(Op.TCurrentFrame, { a: String(target) });
  }

  TCurrentLabel(target: string) {
    return this._call(Op.TCurrentLabel, { a: String(target), text: true });
  }

  TGetProperty(target: string, property: number) {
    return this._call(Op.TGetProperty, { a: String(target), n: property, text: true });
  }

  TGetPropertyAsNumber(target: string, property: number) {
    const text = this.TGetProperty(target, property);
    return text === null ? NaN : +(text as string);
  }

  TGotoFrame(target: string, frame: number) {
    this._call(Op.TGotoFrame, { a: String(target), n: frame });
  }

  TGotoLabel(target: string, label: string) {
    this._call(Op.TGotoLabel, { a: String(target), b: String(label) });
  }

  TPlay(target: string) {
    this._call(Op.TPlay, { a: String(target) });
  }

  TSetProperty(target: string, property: number, value: unknown) {
    this._call(Op.TSetProperty, { a: String(target), n: property, b: String(value) });
  }

  TStopPlay(target: string) {
    this._call(Op.TStopPlay, { a: String(target) });
  }
}
