// The userscript (userscript/), on some of the pages that the extension is tested with.

import { expect, test } from '@playwright/test';
import { type ExtensionBrowser, movieState, type MovieElement } from '../extension/browser';
import { type Sites, startSites } from '../extension/pages';
import { MANAGERS, offerScript } from './managers';

for (const { name, variable, start, allowOtherSites } of MANAGERS) {
  test.describe(name, () => {
    // one browser for them all
    test.describe.configure({ mode: 'default' });
    test.skip(!start, `set ${variable} to test with it`);

    let browser: ExtensionBrowser;
    let sites: Sites;
    let script: Awaited<ReturnType<typeof offerScript>>;
    test.beforeAll(async () => {
      sites = await startSites();
      script = await offerScript(sites.server);
      browser = await start!(sites.server, script.file);
    });
    test.afterAll(async () => {
      await browser?.close();
      await sites?.close();
      await script?.remove();
    });

    for (const [address, what] of [
      ['/plain', 'an <embed>'],
      ['/cross', 'a movie of another site, without CORS headers'],
      ['/late', 'a movie that a script adds later'],
      ['/ruffle', "the site's own Ruffle stands back"],
      ['/ruffle-api', "Ruffle's JavaScript API"],
    ]) {
      test(what, async () => {
        const tab = await browser.open(sites.server.url(address));
        if (address === '/cross') {
          await allowOtherSites?.(browser);
        }

        expect(await movieState(tab)).toBe('running');
        const frames = () =>
          tab.evaluate(() => (document.getElementById('movie') as MovieElement).TotalFrames());
        await expect.poll(frames).toBeGreaterThan(0);
        await tab.close();
      });
    }

    test('a page that forbids WebAssembly says what would play there', async () => {
      test.skip(!!variable, 'nothing shows there with the real managers in Firefox');
      const tab = await browser.open(sites.server.url('/csp'));
      expect(await movieState(tab)).toMatch(/^error[^]*browser extension/);
      await tab.close();
    });
  });
}
