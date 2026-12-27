// The HTML parameters a movie starts with.

import type { ReflashedPlayer } from '../player-element';
import { config, extension } from './config';
import { HTML_PARAMS, type HtmlParams } from './html-params';

/**
 * Completes `player.params`, which has those of the markup: the element's attributes, its config, the page's config and
 * at last `ownParams`, load()'s.
 */
export async function collectParams(player: ReflashedPlayer, ownParams?: HtmlParams): Promise<void> {
  const { params } = player;
  for (const name of HTML_PARAMS) {
    if (!(name in params) && name !== 'align' && player.hasAttribute(name)) {
      params[name] = player.getAttribute(name)!;
    }
  }

  // the visitor's settings
  await extension?.ready;

  for (const settings of [player.config, config()]) {
    const isOwn = settings === player.config;
    for (const [option, value] of Object.entries(settings)) {
      const name = option.toLowerCase() as keyof HtmlParams;
      if (!HTML_PARAMS.includes(name) || name === 'align' || value === null || value === undefined) {
        continue;
      }

      if (isOwn || !(name in params)) {
        params[name] = value as string;
      }
    }
  }

  Object.assign(params, ownParams);

  const flashVars: unknown = params.flashvars;
  if (flashVars && typeof flashVars === 'object') {
    params.flashvars = new URLSearchParams(flashVars as Record<string, string>).toString();
  }
}
