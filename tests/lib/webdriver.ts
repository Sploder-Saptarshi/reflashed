// Browsers that Playwright cannot drive (Firefox as people have it, old Chromes), over WebDriver. Selenium downloads
// the driver that fits a browser by itself. They need a display (Xvfb will do): Firefox has no WebGL without one.

import { spawn } from 'node:child_process';
import { once } from 'node:events';
import { Builder, type WebDriver } from 'selenium-webdriver';
import chrome from 'selenium-webdriver/chrome.js';
import firefox from 'selenium-webdriver/firefox.js';

/** Browsers to test in, as paths; a test without its browser is skipped. */
export const { FIREFOX, FIREFOX115, FIREFOX100, CHROME95 } = process.env;

/** Why a browser that has windows cannot start here, if it cannot. */
export const NO_DISPLAY =
  process.platform === 'linux' && !process.env.DISPLAY && !process.env.WAYLAND_DISPLAY
    ? 'needs a display: set DISPLAY (Xvfb will do)'
    : '';

// Extensions installed by geckodriver 0.37 have no files: Firefox says "Unable to load script". 0.36 cannot install
// them in Firefox 115.
const GECKODRIVER = '0.36.0';
const GECKODRIVER_FOR_OLD = '0.35.0';

/** Selenium takes the versions it should look for from the environment only. */
async function withEnvironment<T>(
  name: string,
  value: string | undefined,
  run: () => Promise<T>,
): Promise<T> {
  const before = process.env[name];
  if (value !== undefined) {
    process.env[name] = value;
  }

  try {
    return await run();
  } finally {
    if (before === undefined) {
      delete process.env[name];
    } else {
      process.env[name] = before;
    }
  }
}

export interface Display {
  /** Such as ":78". */
  name: string;
  close(): void;
}

/** Starts an X server that nothing else uses. */
export async function startDisplay(): Promise<Display> {
  // it writes the number that it took to the file descriptor
  const xvfb = spawn('Xvfb', ['-displayfd', '3', '-screen', '0', '1280x900x24'], {
    stdio: ['ignore', 'ignore', 'ignore', 'pipe'],
  });
  const [number] = (await once(xvfb.stdio[3]!, 'data')) as [Buffer];
  return { name: `:${number.toString().trim()}`, close: () => xvfb.kill() };
}

interface FirefoxOptions {
  /** Firefox 115 or older. */
  isOld?: boolean;
  /** Another display than this process has. */
  display?: string;
  preferences?: Record<string, boolean | number | string>;
}

export async function startFirefox(
  binary: string,
  { isOld = false, display, preferences = {} }: FirefoxOptions = {},
): Promise<WebDriver> {
  const options = new firefox.Options().setBinary(binary);
  const all = {
    'webgl.force-enabled': true,
    // sound without a click
    'media.autoplay.default': 0,
    'media.autoplay.blocking_policy': 0,
    'app.update.enabled': false,
    'datareporting.policy.dataSubmissionEnabled': false,
    ...preferences,
  };
  for (const [name, value] of Object.entries(all)) {
    options.setPreference(name, value);
  }

  const service = new firefox.ServiceBuilder();
  if (display) {
    service.setEnvironment({ ...process.env, DISPLAY: display });
  }

  if (!isOld) {
    // newer ones ask for it before a test may change what is Firefox's own
    service.addArguments('--allow-system-access');
  }

  return withEnvironment('SE_DRIVER_VERSION', isOld ? GECKODRIVER_FOR_OLD : GECKODRIVER, async () =>
    new Builder().forBrowser('firefox').setFirefoxOptions(options).setFirefoxService(service).build(),
  );
}

export async function startChrome(binary: string, version: string, ...args: string[]): Promise<WebDriver> {
  const options = new chrome.Options();
  options.setBinaryPath(binary);
  options.addArguments('--no-sandbox', '--use-gl=swiftshader', ...args);

  return withEnvironment('SE_BROWSER_VERSION', version, async () =>
    new Builder().forBrowser('chrome').setChromeOptions(options).build(),
  );
}

/** Runs a function on the page, and gives what it (or its promise) returns. */
export function evaluate<A extends unknown[], R>(
  driver: WebDriver,
  run: (...args: A) => R,
  ...args: A
): Promise<Awaited<R>> {
  return driver.executeScript(`return (${run})(...${JSON.stringify(args)});`);
}
