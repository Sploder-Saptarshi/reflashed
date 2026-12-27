// The element's size: the page's where it gives one, else the SWF's.

import { addStyles } from '../../common/styles';
import type { SwfHeader } from '../../common/swf-header';

interface Size {
  width: number;
  height: number;
}

/** What the player draws into: CSS pixels, and how many of the display's each of them has. */
export interface View {
  w: number;
  h: number;
  dpr: number;
}

/** The size until the SWF's header has been read. */
export const PLACEHOLDER: Size = { width: 320, height: 240 };

export class ElementSize {
  /** The size as last measured. */
  view: View | null = null;

  /** The size we gave the element; 0: the page's. */
  private _own: Size = { width: 0, height: 0 };
  /** From the page's width and height attributes; '': none. */
  private _page = { width: '', height: '' };
  /** The inline height we gave where the page's came to nothing. */
  private _fallback = '';
  private _openWidth = false;
  private _openHeight = false;
  /** The height follows the width, in the SWF's shape. */
  private _keepsRatio = false;
  private _swf: SwfHeader | null = null;
  private _hasBackground = true;
  /** The page's for its movie, instead of black. */
  private _color = '';
  private _setStyles?: (css: string) => void;

  constructor(
    private readonly _element: HTMLElement,
    private readonly _canvas: () => HTMLCanvasElement,
    private readonly _onChange: (view: View) => void,
  ) {}

  get own(): Readonly<Size> {
    return this._own;
  }

  /**
   * The element came into the page: what has no size (attribute, style or CSS) takes the SWF's once its header is read.
   */
  open(): void {
    const element = this._element;
    const isOpen = (axis: 'width' | 'height') =>
      !element.style[axis] && !element.hasAttribute(axis) && !this._page[axis];
    this._openWidth = isOpen('width') && !element.clientWidth;
    this._openHeight = isOpen('height') && !element.clientHeight;
    this._setOwn(this._openWidth ? PLACEHOLDER.width : 0, this._openHeight ? PLACEHOLDER.height : 0);
  }

  /**
   * The page's width or height attribute. As those of an <embed>, any rule of the page's style sheets beats it: hence a
   * :host rule and not the element's own style.
   */
  setByPage(axis: 'width' | 'height', size: string): void {
    this._page[axis] = size;
    if (axis === 'height') {
      this._keepsRatio = false;
      if (this._element.style.height === this._fallback) {
        this._element.style.height = '';
      }
    }

    this._setOwn();
  }

  /**
   * The SWF's header is read (null: it could not be): the axes the page left open take its size; the height alone, its
   * shape.
   */
  setSwf(swf: SwfHeader | null): void {
    this._swf = swf;
    if (!swf) {
      return;
    }

    const width = this._openWidth && this._isOwn('width');
    const height = this._openHeight && this._isOwn('height');

    this._openWidth = this._openHeight = false;
    if (width || height) {
      this._setOwn(width ? swf.w : 0, width && height ? swf.h : 0);
    }

    this._keepsRatio = height && !width;
    this.fit();
  }

  /** Without its black, the page and the colour it gives the element show. */
  setBackground(hasBackground: boolean): void {
    this._hasBackground = hasBackground;
    this._setOwn();
  }

  setColor(color: string): void {
    this._color = color;
    this._setOwn();
  }

  /** Measures again, and tells the player if something changed. */
  fit(): void {
    const view = this._measure();
    const before = this.view;
    if (!view || (before && before.w === view.w && before.h === view.h && before.dpr === view.dpr)) {
      return;
    }

    this.view = view;
    this._onChange(view);
  }

  /** The size to start the player with, which has to have one. */
  measureForStart(): View {
    this.view = this._measure() ?? {
      w: PLACEHOLDER.width,
      h: PLACEHOLDER.height,
      dpr: window.devicePixelRatio || 1,
    };
    return this.view;
  }

  /**
   * The size where the page gives none. It is a :host rule, not the element's own style, so that whatever the page
   * sets, now or later, wins: pages add the player, call load() and give it a size after that.
   */
  private _setOwn(width = 0, height = 0) {
    this._own = { width: width || this._own.width, height: height || this._own.height };

    const rule = (axis: 'width' | 'height') => {
      const size = this._page[axis] || (this._own[axis] && `${this._own[axis]}px`);
      return size && `${axis}:${size}`;
    };
    const background = this._color || (!this._hasBackground && 'none');
    const rules = [rule('width'), rule('height'), background && `background:${background}`];

    this._setStyles ??= addStyles(this._element.shadowRoot!, '');
    this._setStyles(`:host{${rules.filter(Boolean).join(';')}}`);
  }

  /** Whether the size on this axis is the one we gave. */
  private _isOwn(axis: 'width' | 'height') {
    return (
      !this._element.style[axis] &&
      Math.abs(parseFloat(getComputedStyle(this._element)[axis]) - this._own[axis]) < 0.5
    );
  }

  /** The size in CSS pixels, or null while there is none. The canvas fills the element; Flash does the scaling. */
  private _measure(): View | null {
    const element = this._element;
    const width = element.clientWidth;
    if (!width) {
      return null;
    }

    const ratio = this._swf ? this._swf.h / this._swf.w : PLACEHOLDER.height / PLACEHOLDER.width;
    const fitting = Math.max(1, Math.round(width * ratio));
    if (this._keepsRatio) {
      this._setOwn(0, fitting);
    }

    let height = element.clientHeight;
    // height:% in a parent without a height, or only a width given
    if (height < 8) {
      height = fitting;
      if (element.style.height !== height + 'px') {
        element.style.height = this._fallback = height + 'px';
      }
    }

    const { style } = this._canvas();
    style.width = '';
    style.height = '';
    return { w: width, h: height, dpr: window.devicePixelRatio || 1 };
  }
}
