// What the two fuzzers share: a run for each seed, a browser that is replaced often, and a report of what went wrong.

import { chromium, type Browser } from '@playwright/test';
import { CHROMIUM } from '../lib/browser';

/** What the player or the page says when the machine code went wrong, or the page did not answer. */
export const TRAP =
  /RuntimeError|unreachable|out of bounds|signature mismatch|table index|crash|closed|hang/i;

export const HANG = 'hang';

export async function withTimeout<T>(work: Promise<T>, milliseconds: number): Promise<T> {
  let timer: NodeJS.Timeout | undefined;
  const hang = new Promise<never>((_resolve, reject) => {
    timer = setTimeout(() => reject(new Error(HANG)), milliseconds);
  });

  try {
    return await Promise.race([work, hang]);
  } finally {
    clearTimeout(timer);
  }
}

export interface Runs {
  first: number;
  count: number;
  /** A new browser after so many, and after each problem. */
  perBrowser: number;
  /** Gives what went wrong, if anything did. */
  run(browser: Browser, seed: number): Promise<string | null>;
}

/** Resolves to how many went wrong. */
export async function runSeeds({ first, count, perBrowser, run }: Runs): Promise<number> {
  const launch = () => chromium.launch({ ...CHROMIUM, args: [...CHROMIUM.args!, '--mute-audio'] });
  let browser = await launch();
  let bad = 0;

  for (let i = 0; i < count; i++) {
    const problem = await run(browser, first + i);
    if (problem !== null) {
      bad++;
      console.log(`BAD ${first + i} ${problem}`);
    }

    if (problem !== null || (i + 1) % perBrowser === 0) {
      await browser.close().catch(() => {});
      browser = await launch();
      console.log(`${i + 1}/${count}, ${bad} bad`);
    }
  }

  await browser.close();
  console.log(`${count} runs, ${bad} bad`);
  return bad;
}
