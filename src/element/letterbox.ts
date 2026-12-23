// The option letterbox 'on': black bars over what lies outside the stage.

interface Area {
  w: number;
  h: number;
}

/** How wide the bars at the left and right (x), or at the top and bottom (y), are when a movie is shown whole. */
function barSizes(view: Area, movie: Area) {
  const scale = Math.min(view.w / movie.w, view.h / movie.h);
  return {
    x: Math.max(0, (view.w - movie.w * scale) / 2),
    y: Math.max(0, (view.h - movie.h * scale) / 2),
  };
}

export class Letterbox {
  private _drawn = '';

  constructor(private readonly _stage: Element) {}

  /** Called for every frame: touches the page only when the bars change. */
  draw(view: Area, movie: Area) {
    const { x, y } = barSizes(view, movie);
    this._draw(x, y);
  }

  clear() {
    this._draw(0, 0);
  }

  private _draw(x: number, y: number) {
    const key = x.toFixed(2) + ' ' + y.toFixed(2);
    if (key === this._drawn) {
      return;
    }

    this._drawn = key;
    this._stage.querySelectorAll('.bar').forEach((bar) => bar.remove());

    const sides = x > 0.5 ? ['left', 'right'] : y > 0.5 ? ['top', 'bottom'] : [];
    for (const side of sides) {
      const bar = document.createElement('div');
      const extent = x > 0.5 ? `top:0;bottom:0;width:${x}px` : `left:0;right:0;height:${y}px`;
      bar.className = 'bar';
      bar.style.cssText = `position:absolute;background:#000;pointer-events:none;${extent};${side}:0`;
      this._stage.append(bar);
    }
  }
}
