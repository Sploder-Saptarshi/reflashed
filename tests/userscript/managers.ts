// Browsers that run a userscript: Chromium with stand-ins for a manager, and Firefox with the managers themselves,
// whose .xpi files (from addons.mozilla.org) VIOLENTMONKEY, TAMPERMONKEY and GREASEMONKEY name.

import { mkdtemp, readFile, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { By, type WebDriver } from 'selenium-webdriver';
import type firefox from 'selenium-webdriver/firefox.js';
import { buildUserscript } from '../../scripts/userscript';
import { type ExtensionBrowser, PlaywrightBrowser, WebDriverBrowser } from '../extension/browser';
import type { TestServer } from '../lib/server';
import { FIREFOX, NO_DISPLAY, startFirefox } from '../lib/webdriver';

const SCRIPT = '/reflashed.user.js';

/** Builds the script for the server's player, and has the server offer it. Gives the file. */
export async function offerScript(server: TestServer): Promise<{ file: string; remove(): Promise<void> }> {
  const folder = await mkdtemp(path.join(tmpdir(), 'reflashed-userscript-'));
  const file = path.join(folder, 'reflashed.user.js');
  await buildUserscript(file, server.url());
  server.file(SCRIPT, file);
  return { file, remove: () => rm(folder, { recursive: true, force: true }) };
}

// ---- the stand-in

interface Sent {
  method: string;
  url: string;
  headers?: Record<string, string>;
  body: string | null;
}

/** What a manager's background script does with GM_xmlhttpRequest. */
async function send({ method, url, headers, body }: Sent) {
  const response = await fetch(url, {
    method,
    headers,
    body: body ? Buffer.from(body, 'base64') : undefined,
  });
  return {
    status: response.status,
    finalUrl: response.url,
    responseHeaders: [...response.headers].map(([name, value]) => `${name}: ${value}`).join('\r\n'),
    base64: Buffer.from(await response.arrayBuffer()).toString('base64'),
  };
}

/** The script in the page's world as Tampermonkey and Violentmonkey run it: `window` is an object of theirs. */
const asManagersDo = (script: string) => `(() => {
  const unsafeWindow = window;
  const { sendForManager } = window;
  const toBase64 = async (blob) =>
    btoa(Array.from(new Uint8Array(await blob.arrayBuffer()), (byte) => String.fromCharCode(byte)).join(''));

  // the manager's storage: the test answers these addresses, on every site
  const stored = (method, key, value) => {
    try {
      const request = new XMLHttpRequest();
      request.open(method, '/__manager__/' + key, false);
      request.send(value);
      return request.responseText;
    } catch {
      return ''; // a page that forbids connections
    }
  };
  const GM_getValue = (key) => stored('GET', key);
  const GM_setValue = (key, value) => void stored('POST', key, value);
  const GM_openInTab = (url) => window.open(url);
  const GM_xmlhttpRequest = async ({ method, url, headers, data, onload, onerror }) => {
    try {
      const { base64, ...answer } = await sendForManager({ method, url, headers, body: data ? await toBase64(data) : null });
      onload({ ...answer, response: Uint8Array.from(atob(base64), (c) => c.charCodeAt(0)).buffer });
    } catch (e) {
      onerror({ error: String(e) });
    }
  };

  ((window) => {
    ${script}
  })(Object.create(null));
})();`;

async function startStandIn(_server: TestServer, file: string): Promise<ExtensionBrowser> {
  const browser = await PlaywrightBrowser.start();
  await addStandIn(browser, file);
  return browser;
}

/** Puts the script into a browser, which may have the extension too. */
export async function addStandIn(browser: PlaywrightBrowser, file: string): Promise<void> {
  await browser.context.exposeFunction('sendForManager', send);
  const values = new Map<string, string>();
  await browser.context.route('**/__manager__/*', async (route) => {
    const key = route.request().url().split('/').pop()!;
    if (route.request().method() === 'POST') {
      values.set(key, route.request().postData() ?? '');
    }

    await route.fulfill({ body: values.get(key) ?? '' });
  });
  await browser.context.addInitScript(asManagersDo(await readFile(file, 'utf8')));
}

// ---- the stand-in for Userscripts (Safari): the script in a world of its own, with that manager's GM functions

/** Userscripts has no unsafeWindow and no GM_getValue, and names the address after redirects responseURL. */
const asUserscriptsDoes = (script: string) => `(async (GM, GM_info, GM_xmlhttpRequest) => {
  // Userscripts asks its background page for the scripts first, so one never runs before the document has begun
  await fetch('/__manager__/ready');
${script}
})(
  {
    getValue: async (key) => (await (await fetch('/__manager__/' + key)).text()) || undefined,
    setValue: async (key, value) => void (await fetch('/__manager__/' + key, { method: 'POST', body: value })),
    openInTab: async (url) => void window.open(url),
  },
  { scriptHandler: 'Userscripts' },
  async ({ method, url, headers, data, onload, onerror }) => {
    const body = data ? btoa(String.fromCharCode(...new Uint8Array(await data.arrayBuffer()))) : null;
    const sent = await fetch('/__manager__/send', {
      method: 'POST',
      body: JSON.stringify({ method, url, headers, body }),
    });
    const { base64, finalUrl, ...answer } = await sent.json();
    if (base64 === undefined) {
      onerror({ error: 'the request failed' });
    } else {
      const bytes = Uint8Array.from(atob(base64), (c) => c.charCodeAt(0));
      onload({ ...answer, responseURL: finalUrl, response: bytes.buffer });
    }
  },
);`;

async function startUserscripts(_server: TestServer, file: string): Promise<ExtensionBrowser> {
  const browser = await PlaywrightBrowser.start();
  const source = asUserscriptsDoes(await readFile(file, 'utf8'));
  const { context } = browser;
  const values = new Map<string, string>();
  await context.route('**/__manager__/*', async (route) => {
    const request = route.request();
    const key = request.url().split('/').pop()!;
    if (key === 'ready' && request.frame().url().endsWith('?late-script')) {
      // long enough for the page and its own scripts to be done
      await new Promise((done) => setTimeout(done, 3000));
    }

    if (key === 'send') {
      await route.fulfill({ json: await send(request.postDataJSON() as Sent).catch(() => ({})) });
      return;
    }

    if (request.method() === 'POST') {
      values.set(key, request.postData() ?? '');
    }

    await route.fulfill({ body: values.get(key) ?? '' });
  });
  const newPage = context.newPage.bind(context);
  context.newPage = async () => {
    const page = await newPage();
    const session = await context.newCDPSession(page);
    await session.send('Page.enable');
    await session.send('Page.addScriptToEvaluateOnNewDocument', { source, worldName: 'userscripts' });
    return page;
  };
  return browser;
}

// ---- the managers

/** Presses a button of the manager's, in whichever tab it comes. */
async function press(driver: WebDriver, button: By): Promise<void> {
  await driver.wait(async () => {
    for (const handle of await driver.getAllWindowHandles()) {
      await driver.switchTo().window(handle);
      const [found] = await driver.findElements(button);
      if (found && (await found.isEnabled())) {
        await found.click();
        return true;
      }
    }

    return false;
  }, 20_000);
}

async function startManager(server: TestServer, addon: string, install: By): Promise<ExtensionBrowser> {
  const driver = (await startFirefox(FIREFOX!)) as firefox.Driver;
  await driver.installAddon(addon, true);
  const browser = new WebDriverBrowser(driver);
  // The manager takes a moment to begin, and nothing tells a test when it has: no event, no page to ask
  await driver.sleep(3000);
  await browser.open(server.url('/movies/data.txt'));
  // WebDriver would wait for an address that the manager takes over
  await driver.executeScript('location.href = arguments[0];', server.url(SCRIPT));
  await press(driver, install);
  // it saves the script after the click, and says nothing of that either
  await driver.sleep(2000);
  return browser;
}

export interface Manager {
  name: string;
  /** Set for the real managers: why their tests are skipped where `start` is null. */
  missing?: string;
  start: ((server: TestServer, file: string) => Promise<ExtensionBrowser>) | null;
  /** Whether the settings page can switch the player off: the manager can read settings before a page runs. */
  noSwitches?: boolean;
  /** Says yes to what it asks before a script's first request to another site. */
  allowOtherSites?: (browser: ExtensionBrowser) => Promise<void>;
}

const manager = (name: string, variable: string, button: By): Manager => {
  const addon = process.env[variable];
  const isThere = !!FIREFOX && !!addon;
  return {
    name,
    missing: isThere ? NO_DISPLAY : `set FIREFOX and ${variable} to test with it`,
    start: isThere && !NO_DISPLAY ? (server) => startManager(server, addon, button) : null,
  };
};

export const MANAGERS: Manager[] = [
  { name: 'a stand-in', start: startStandIn },
  {
    name: 'a stand-in for Userscripts (Safari)',
    start: startUserscripts,
    noSwitches: true,
  },
  manager('Violentmonkey', 'VIOLENTMONKEY', By.id('confirm')),
  {
    ...manager('Tampermonkey', 'TAMPERMONKEY', By.css('input[value="Install"]')),
    allowOtherSites: (browser) =>
      press((browser as WebDriverBrowser).driver, By.xpath('//*[text()="Always allow"]')),
  },
  manager('Greasemonkey', 'GREASEMONKEY', By.id('btn-install')),
];
