// The HTML parameters of <object> and <embed>, by their names in lower case.

export const HTML_PARAMS = [
  'flashvars',
  'bgcolor',
  'allowscriptaccess',
  'base',
  'scale',
  'salign',
  'wmode',
  'quality',
  'menu',
  'allowfullscreen',
  'allowfullscreeninteractive',
  'allownetworking',
  'align',
  'play',
  'loop',
] as const;

export type HtmlParams = Partial<Record<(typeof HTML_PARAMS)[number], string>>;

/** A width or height attribute as CSS: 550 is 550px; null: not a length. */
export function cssSize(value: string | null | undefined): string | null {
  const text = value?.trim() ?? '';
  if (/^\d+(\.\d+)?$/.test(text)) {
    return text + 'px';
  }

  return /^\d+(\.\d+)?(%|px|em|rem|vw|vh)$/.test(text) ? text : null;
}

export const isTransparent = (params: HtmlParams) => /^transparent$/i.test(params.wmode ?? '');
