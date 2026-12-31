const withoutProtocol = (url: string) => url.replace(/^\w+:/, '');

const DOT_FOLDERS = /[/\\](\.|%2e){1,2}([/\\]|$)/i;

/**
 * Where an answer is from, for the movie: Flash Player gives the address after redirects. Where the page's own rewriting
 * sent the request, other than to https, is not the movie's business: that stays the address that was asked for.
 */
export function finalAddress(asked: string, sent: string, answered: string): string {
  // The player refuses an answer from an address with "." or ".." folders in it, and the plug-in never had one: the
  // browser had resolved them
  const own = DOT_FOLDERS.test(asked.split(/[?#]/)[0]) ? new URL(asked, location.href).href : asked;
  const isRewritten = withoutProtocol(sent) !== withoutProtocol(asked);
  if (isRewritten || !/^https?:/.test(answered)) {
    return own;
  }

  const sentTo = new URL(sent, location.href);
  sentTo.hash = '';
  return sentTo.href === answered ? own : answered;
}
