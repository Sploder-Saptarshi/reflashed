const withoutProtocol = (url: string) => url.replace(/^\w+:/, '');

/**
 * Where an answer is from, for the movie: Flash Player gives the address after redirects. Where the page's own rewriting
 * sent the request, other than to https, is not the movie's business: that stays the address that was asked for.
 */
export function finalAddress(asked: string, sent: string, answered: string): string {
  const isRewritten = withoutProtocol(sent) !== withoutProtocol(asked);
  if (isRewritten || !/^https?:/.test(answered)) {
    return asked;
  }

  const sentTo = new URL(sent, location.href);
  sentTo.hash = '';
  return sentTo.href === answered ? asked : answered;
}
