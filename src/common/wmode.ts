/**
 * Whether the HTML parameter wmode asks for a transparent movie. No spaces around the word, as the C side reads it
 * (platform/page/page_look.c); the places that allow them trim it first.
 */
export const isTransparent = (wmode: string | undefined) => /^transparent$/i.test(wmode ?? '');
