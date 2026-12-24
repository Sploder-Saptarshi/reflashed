// Browsers that run a userscript: Chromium with a stand-in for a manager, and Firefox with the managers themselves, whose
// .xpi files (from addons.mozilla.org) VIOLENTMONKEY, TAMPERMONKEY and GREASEMONKEY name.

import { mkdtemp, readFile, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { By, type WebDriver } from 'selenium-webdriver';
import type firefox from 'selenium-webdriver/firefox.js';
import { buildUserscript } from '../../scripts/userscript';
import { type ExtensionBrowser, PlaywrightBrowser, WebDriverBrowser } from '../extension/browser';
import type { TestServer } from '../lib/server';
import { FIREFOX, startFirefox } from '../lib/webdriver';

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
  // the manager takes a moment to begin
  await driver.sleep(3000);
  await browser.open(server.url('/movies/data.txt'));
  // WebDriver would wait for an address that the manager takes over
  await driver.executeScript('location.href = arguments[0];', server.url(SCRIPT));
  await press(driver, install);
  await driver.sleep(2000);
  return browser;
}

export interface Manager {
  name: string;
  /** What to set to test with it. */
  variable?: string;
  start: ((server: TestServer, file: string) => Promise<ExtensionBrowser>) | null;
  /** Says yes to what it asks before a script's first request to another site. */
  allowOtherSites?: (browser: ExtensionBrowser) => Promise<void>;
}

const manager = (name: string, variable: string, button: By): Manager => {
  const addon = process.env[variable];
  return {
    name,
    variable: `FIREFOX and ${variable}`,
    start: FIREFOX && addon ? (server) => startManager(server, addon, button) : null,
  };
};

export const MANAGERS: Manager[] = [
  { name: 'a stand-in', start: startStandIn },
  manager('Violentmonkey', 'VIOLENTMONKEY', By.id('confirm')),
  {
    ...manager('Tampermonkey', 'TAMPERMONKEY', By.css('input[value="Install"]')),
    allowOtherSites: (browser) =>
      press((browser as WebDriverBrowser).driver, By.xpath('//*[text()="Always allow"]')),
  },
  manager('Greasemonkey', 'GREASEMONKEY', By.id('btn-install')),
];
