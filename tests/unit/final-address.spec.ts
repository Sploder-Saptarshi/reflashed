// The address that a movie sees for an answer (src/common/final-address.ts).

import { expect, test } from '@playwright/test';
import { finalAddress } from '../../src/common/final-address';
import { fakePage } from './lib/page';

fakePage('https://www.site.com/page.html');

const ASKED = 'http://a.com/x.swf';
const UPGRADED = 'https://a.com/x.swf';

for (const [what, sent, answered, seen] of [
  ['no redirect', ASKED, ASKED, ASKED],
  ['no redirect, over https', UPGRADED, UPGRADED, ASKED],
  ['redirected', ASKED, 'http://b.com/y.swf', 'http://b.com/y.swf'],
  ['redirected to https by the server', ASKED, UPGRADED, UPGRADED],
  ['redirected, asked over https', UPGRADED, 'https://b.com/y.swf', 'https://b.com/y.swf'],
  ["rewritten by the page's rules", 'https://proxy.com/?a.com/x.swf', 'https://proxy.com/z', ASKED],
  ['an answer without an address', ASKED, '', ASKED],
  ['an answer the page made', ASKED, 'blob:https://www.site.com/1', ASKED],
]) {
  test(what, () => expect(finalAddress(ASKED, sent, answered)).toBe(seen));
}

test('neither spaces nor a fragment are a redirect', () => {
  const asked = 'http://a.com/a b.swf#top';
  expect(finalAddress(asked, asked, 'http://a.com/a%20b.swf')).toBe(asked);
});

test('the address has no "." or ".." folders, as the browser gave it to the plug-in', () => {
  const resolved = 'http://a.com/x.swf?up=/../';
  for (const asked of ['http://a.com/com/../x.swf?up=/../', 'http://a.com/./b/%2E%2e/x.swf?up=/../']) {
    expect(finalAddress(asked, asked, resolved)).toBe(resolved);
    expect(finalAddress(asked, 'https://proxy.com/x', 'https://proxy.com/x')).toBe(resolved);
  }
});
