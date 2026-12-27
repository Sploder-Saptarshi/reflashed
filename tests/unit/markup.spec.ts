// The parameters that a movie starts with, from its markup, the element's attributes and the page's and the player's
// config (src/element/options; the order is docs/API.md's).

import { expect, test } from '@playwright/test';
import type { HtmlParams } from '../../src/element/options/html-params';
import type { ReflashedPlayer } from '../../src/element/player-element';
import { fakePage } from './lib/page';

fakePage();

interface Markup {
  /** Of the <object> or <embed>. */
  params?: Record<string, string>;
  attributes?: Record<string, string>;
  pageConfig?: Record<string, unknown>;
  playerConfig?: Record<string, unknown>;
  /** load()'s. */
  own?: HtmlParams;
}

async function paramsOf({ params = {}, attributes = {}, pageConfig = {}, playerConfig = {}, own }: Markup) {
  const { Reflashed } = await import('../../src/element/options/config');
  const { collectParams } = await import('../../src/element/options/collect-params');
  Reflashed.config = pageConfig as unknown as typeof Reflashed.config;

  const player = {
    params: { ...params },
    config: playerConfig,
    hasAttribute: (name: string) => name in attributes,
    getAttribute: (name: string) => attributes[name],
  } as unknown as ReflashedPlayer;
  await collectParams(player, own);
  return player.params;
}

test("the player's config wins over the markup, which wins over the page's config", async () => {
  expect(
    await paramsOf({
      params: { scale: 'markup', salign: 'markup', quality: 'markup' },
      attributes: { salign: 'attribute', wmode: 'attribute', base: 'attribute' },
      pageConfig: { quality: 'page', base: 'page', menu: 'page', loop: null },
      playerConfig: { scale: 'player', wmode: 'player' },
      own: { menu: 'load' },
    }),
  ).toEqual({
    scale: 'player',
    salign: 'markup',
    quality: 'markup',
    wmode: 'player',
    base: 'attribute',
    menu: 'load',
  });
});

test("names in any case; other options are not the movie's parameters", async () => {
  const params = await paramsOf({
    pageConfig: { allowScriptAccess: 'always', allowFullScreen: 'true', volume: 0.5, autoplay: 'on' },
  });
  expect(params).toEqual({ allowscriptaccess: 'always', allowfullscreen: 'true' });
});

// the element's align says where it stands on the page, as <embed align> does
test('align is taken from the markup only, not from the element or a config', async () => {
  const params = await paramsOf({ attributes: { align: 'left' }, playerConfig: { align: 'right' } });
  expect(params).toEqual({});
});

test('flashVars may be an object', async () => {
  const params = await paramsOf({ own: { flashvars: { level: 3, name: 'a&b=c d' } as unknown as string } });
  expect(Object.fromEntries(new URLSearchParams(params.flashvars))).toEqual({ level: '3', name: 'a&b=c d' });
});

test("an attribute's text as an option", async () => {
  const { attributeName, attributeValue } = await import('../../src/element/options/config');
  const valueOf = (text: string) => attributeValue('volume', text);
  expect(attributeName('allowScriptAccess')).toBe('allow-script-access');
  expect(['', 'true', 'false', '0.5', '42'].map(valueOf)).toEqual([true, true, false, 0.5, 42]);
  expect(valueOf(' {"south": 32}')).toEqual({ south: 32 });
  // texts that only look like numbers
  expect(['1e3', '-1', '#ff0000', '1.2.3'].map(valueOf)).toEqual(['1e3', '-1', '#ff0000', '1.2.3']);
});

test('width and height as CSS', async () => {
  const { cssSize } = await import('../../src/element/options/html-params');
  expect(['550', ' 100% ', '2.5em', '80vh'].map(cssSize)).toEqual(['550px', '100%', '2.5em', '80vh']);
  // what would put other CSS into the page's style is not a length
  expect(['', 'auto', '-5', '10px;color:red', 'calc(1px)', null].map(cssSize)).toEqual(Array(6).fill(null));
});
