// An element's attributes as options (src/element/options/config.ts).

import { expect, test } from '@playwright/test';
import { fakePage } from './lib/page';

fakePage();

test('an attribute with malformed JSON is ignored, with one warning however often it is asked for', async () => {
  const { attributeValue } = await import('../../src/element/options/config');
  const warnings: string[] = [];
  const { warn } = console;
  console.warn = (text: string) => warnings.push(text);
  try {
    expect([attributeValue('url-rewrites', '[oops'), attributeValue('url-rewrites', '[oops')]).toEqual([
      undefined,
      undefined,
    ]);
  } finally {
    console.warn = warn;
  }

  expect(warnings).toEqual([expect.stringContaining('url-rewrites')]);
});
